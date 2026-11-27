#include "hdmi_backend.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include "osd/presenter.h"
#ifdef DRONE_OSD_PROBE_HAS_CAMERA
#include "platform/rk3576/ar0234_camera_frame_source.h"
#include "platform/rk3576/sc233hgs_camera_frame_source.h"
#include "platform/rk3576/rk3576_camera_capture_base.h"
#include <yaml-cpp/yaml.h>
#endif
#include <opencv2/imgproc.hpp>

namespace {
using namespace std::chrono_literals;

constexpr char USAGE[]{"usage: osd_hdmi_probe [seconds_per_open: 1..3600] [openings: 1..20] [--camera <camera.yaml>]"};
static_assert(std::atomic<int>::is_always_lock_free);
std::atomic<int> g_stop_signal{};

void requestStop(int signal) { g_stop_signal.store(signal, std::memory_order_relaxed); }
bool stopRequested() { return g_stop_signal.load(std::memory_order_relaxed) != 0; }

struct ProbeOptions {
    int seconds{3};
    int openings{2};
    std::string camera_path{};
};

ProbeOptions parseOptions(int argc, char **argv) {
    ProbeOptions options{};
    int position{};
    for (int index{1}; index < argc; ++index) {
        const std::string argument{argv[index]};
        if (argument == "--camera") {
            if (!options.camera_path.empty() || index + 1 == argc) {
                throw std::invalid_argument(USAGE);
            }
            options.camera_path = argv[++index];
            if (options.camera_path.empty() || options.camera_path.rfind("--", 0) == 0) {
                throw std::invalid_argument(USAGE);
            }
            continue;
        }
        if (position >= 2 || argument.rfind("--", 0) == 0) {
            throw std::invalid_argument(USAGE);
        }
        std::size_t end{};
        int value{};
        try {
            value = std::stoi(argument, &end);
        } catch (const std::logic_error &) {
            throw std::invalid_argument(USAGE);
        }
        if (end != argument.size() || value < 1 || value > (position == 0 ? 3600 : 20)) {
            throw std::invalid_argument(USAGE);
        }
        (position == 0 ? options.seconds : options.openings) = value;
        ++position;
    }
    return options;
}

#ifdef DRONE_OSD_PROBE_HAS_CAMERA
template <typename T>
T readOptional(const YAML::Node &map, const char *name, T fallback) {
    const auto value{map[name]};
    return value ? value.as<T>() : fallback;
}

FrameSourceConfig readCameraConfig(const std::string &path) {
    try {
        const auto params{YAML::LoadFile(path)["drone_tracker_node"]["ros__parameters"]};
        const auto camera{params["mv_camera"]};
        FrameSourceConfig config{};
        config.path = params["video_source"].as<std::string>();
        const bool shorthand{config.path.rfind("video", 0) == 0 && config.path.size() > 5
            && std::all_of(config.path.begin() + 5, config.path.end(), [](char c) { return c >= '0' && c <= '9'; })};
        if (shorthand) {
            config.path.insert(0, "/dev/");
        }
        if (config.path.rfind("/dev/", 0) != 0 || config.path.size() == 5) {
            throw std::invalid_argument("video_source must select a camera device");
        }
        const auto sensor{readOptional<std::string>(camera, "sensor_model", "ar0234")};
        if (sensor == "sc233hgs") {
            config.camera_sensor_model = CameraSensorModel::Sc233hgs;
        } else if (sensor != "ar0234") {
            throw std::invalid_argument("mv_camera.sensor_model must be ar0234 or sc233hgs");
        }
        const auto mode{camera["capture_mode"].as<std::string>()};
        if (mode != "continuous" && mode != "software_trigger") {
            throw std::invalid_argument("mv_camera.capture_mode must be continuous or software_trigger");
        }
        config.trigger_mode = mode == "software_trigger";
        config.camera_trigger_rate_hz = camera["trigger_rate_hz"].as<double>();
        config.camera_media_device = camera["media_device"].as<std::string>();
        config.camera_sensor_entity = camera["sensor_entity"].as<std::string>();
        config.camera_buffer_count = readOptional(camera, "buffer_count", 4);
        config.width = readOptional(camera, "width_px", 1920);
        config.height = readOptional(camera, "height_px", 1920);
        config.fps = readOptional(camera, "fps", 30);
        config.output_width = readOptional(camera, "output_width_px", 640);
        config.output_height = readOptional(camera, "output_height_px", 640);
        config.flip = readOptional(camera, "flip", false);
        config.mirror = readOptional(camera, "mirror", false);
        config.use_history_timestamp = readOptional(params, "use_history_timestamp", false);
        rk3576::validateCameraConfig(config);
        return config;
    } catch (const std::exception &error) {
        throw std::invalid_argument("Invalid camera configuration " + path + ": " + error.what());
    }
}

std::unique_ptr<FrameSource> startCamera(const FrameSourceConfig &config) {
    try {
        std::unique_ptr<FrameSource> camera{};
        if (config.camera_sensor_model == CameraSensorModel::Sc233hgs) {
            camera = std::make_unique<rk3576::Sc233hgsCameraFrameSource>(config);
        } else {
            camera = std::make_unique<rk3576::Ar0234CameraFrameSource>(config);
        }
        if (!camera->start()) {
            throw std::runtime_error(camera->status().reason);
        }
        return camera;
    } catch (const std::exception &error) {
        throw std::runtime_error("Camera startup failed for " + config.path + ": " + error.what());
    }
}
#endif

class View final : public FrameReadView {
public:
    explicit View(cv::Mat image) : image_{std::move(image)} {}
    int width() const noexcept override { return image_.cols; }
    int height() const noexcept override { return image_.rows; }
    FramePixelFormat pixelFormat() const noexcept override {
        return image_.channels() == 1 ? FramePixelFormat::Gray8 : FramePixelFormat::Bgr8;
    }
    std::size_t rowStrideBytes() const noexcept override { return image_.step; }
    const cv::Mat &mat() const noexcept override { return image_; }
private:
    cv::Mat image_;
};
class ProbeFrame final : public Frame {
public:
    ProbeFrame(bool color, std::uint64_t sequence)
        : image_{1200, 1936, color ? CV_8UC3 : CV_8UC1, cv::Scalar{80, 80, 80}}, sequence_{sequence} {
        image_ = image_(cv::Rect{0, 0, 1920, 1200});
        if (color) {
            image_(cv::Rect{0, 0, 960, 1200}).setTo(cv::Scalar{0, 0, 255});
            image_(cv::Rect{960, 0, 960, 1200}).setTo(cv::Scalar{255, 0, 0});
        } else {
            for (int x{0}; x < image_.cols; ++x) {
                image_.col(x).setTo(x * 255 / image_.cols);
            }
        }
        cv::putText(image_, "FRAME " + std::to_string(sequence), {600, 650}, cv::FONT_HERSHEY_SIMPLEX,
                    3.0, cv::Scalar{255, 255, 255}, 6);
    }
    int width() const noexcept override { return image_.cols; }
    int height() const noexcept override { return image_.rows; }
    FramePixelFormat pixelFormat() const noexcept override {
        return image_.channels() == 1 ? FramePixelFormat::Gray8 : FramePixelFormat::Bgr8;
    }
    std::uint64_t timestampUs() const noexcept override { return 123456 + sequence_; }
    std::unique_ptr<FrameReadView> mapRead() const override { return std::make_unique<View>(image_); }
private:
    cv::Mat image_;
    std::uint64_t sequence_{};
};

void checkDisplay(const osd::OsdPresenter &presenter) {
    const auto failure{presenter.failure()};
    if (!failure.empty()) {
        throw std::runtime_error(failure);
    }
}

void displayFrames(osd::OsdPresenter &presenter, std::uint64_t round, std::chrono::seconds duration,
                   const std::function<FrameRef()> &read_camera_frame = {}) {
    std::uint64_t sequence{};
    auto deadline{osd::SteadyClock::now() + (read_camera_frame ? 5s : duration)};
    while (!stopRequested() && osd::SteadyClock::now() < deadline) {
        checkDisplay(presenter);
        FrameRef frame{};
        if (read_camera_frame) {
            frame = read_camera_frame();
            if (!frame) {
                continue;
            }
            if (stopRequested()) {
                break;
            }
            if (sequence == 0) {
                deadline = osd::SteadyClock::now() + duration;
            } else if (osd::SteadyClock::now() >= deadline) {
                break;
            }
        } else {
            const bool color{(sequence / 30) % 2 != 0};
            frame = std::make_shared<ProbeFrame>(color, sequence + 1);
        }

        ++sequence;
        const int box_width{std::min(100, frame->width())};
        const int box_height{std::min(100, frame->height())};
        const int travel{std::max(1, frame->width() - box_width - 20)};
        const osd::DisplayBox box{static_cast<double>((sequence * 20) % travel),
            static_cast<double>(std::min(frame->height() / 4, frame->height() - box_height)),
            static_cast<double>(box_width), static_cast<double>(box_height), std::to_string(sequence)};
        const std::uint64_t timestamp{frame->timestampUs()};
        presenter.submit({std::move(frame), round, sequence, timestamp, 2, {box}});
        if (!read_camera_frame) {
            std::this_thread::sleep_for(50ms);
        }
    }
    if (read_camera_frame && !stopRequested() && sequence == 0) {
        throw std::runtime_error("Camera capture failed: no usable frame within 5 seconds");
    }
    presenter.endRound(round, osd::DisplayStatus::Stopped);
}

#ifdef DRONE_OSD_PROBE_HAS_CAMERA
void displayCamera(osd::OsdPresenter &presenter, std::uint64_t round, std::chrono::seconds duration,
                   const FrameSourceConfig &config) {
    const auto camera{startCamera(config)};
    displayFrames(presenter, round, duration, [&camera] {
        FrameRef frame{};
        if (!camera->waitFrame(frame, 50ms)) {
            const auto status{camera->status()};
            if (status.state != FrameSourceState::Running) {
                throw std::runtime_error("Camera capture failed: " + status.reason);
            }
        }
        return frame;
    });
    if (!camera->stop()) {
        throw std::runtime_error("Camera capture or shutdown failed: " + camera->status().reason);
    }
}
#endif

void runOpening(const std::function<void(osd::OsdPresenter &, std::uint64_t)> &display, int reopening) {
    osd::OsdPresenter presenter{rk3576::createHdmiBackend({})};
    presenter.start();
    const auto round{presenter.beginRound()};
    if (!stopRequested()) {
        display(presenter, round);
    }

    // Leave time to observe the frozen image with the box cleared.
    const auto stopped_until{osd::SteadyClock::now() + 5s};
    while (!stopRequested() && osd::SteadyClock::now() < stopped_until) {
        checkDisplay(presenter);
        std::this_thread::sleep_until(std::min(stopped_until, osd::SteadyClock::now() + 50ms));
    }
    // Shutdown interrupts a pending HDMI flip, so report display failures before requesting it.
    checkDisplay(presenter);
    presenter.shutdown();
    const auto counts{presenter.counters()};
    if (!stopRequested() && counts.displayed == 0) {
        throw std::runtime_error("OSD probe did not display input");
    }
    std::cout << "reopen=" << reopening << " submitted=" << counts.submitted
              << " replaced=" << counts.replaced << " displayed=" << counts.displayed
              << " refreshes=" << counts.refreshes << '\n';
}
} // namespace

int main(int argc, char **argv) {
    try {
        const auto options{parseOptions(argc, argv)};
        const std::chrono::seconds duration{options.seconds};
        std::function<void(osd::OsdPresenter &, std::uint64_t)> display{[duration](auto &presenter, auto round) {
            displayFrames(presenter, round, duration);
        }};
        if (!options.camera_path.empty()) {
#ifdef DRONE_OSD_PROBE_HAS_CAMERA
            display = [duration, config = readCameraConfig(options.camera_path)](auto &presenter, auto round) {
                displayCamera(presenter, round, duration, config);
            };
#else
            throw std::invalid_argument("Camera support is unavailable in this build");
#endif
        }
        std::signal(SIGINT, requestStop);
        std::signal(SIGTERM, requestStop);
        for (int reopening{0}; reopening < options.openings && !stopRequested(); ++reopening) {
            runOpening(display, reopening);
        }
        const int signal{g_stop_signal.load(std::memory_order_relaxed)};
        return signal ? 128 + signal : 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
