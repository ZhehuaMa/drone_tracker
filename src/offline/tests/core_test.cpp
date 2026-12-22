#include "offline/clock.h"
#include "offline/config.h"
#include "offline/frame_source.h"
#include "offline/output_recorder.h"
#include "offline/playback.h"
#include "offline/video_cache.h"
#include "platform/rk3576/host_frame.h"

#include <atomic>
#include <fstream>
#include <iostream>
#include <thread>
#include <unistd.h>
#include <yaml-cpp/yaml.h>
#include <sensor_msgs/msg/image.hpp>

namespace {
void require(bool condition, const char *message) {
    if (!condition) { throw std::runtime_error(message); }
}
template<class Work> void rejects(Work work, const char *message) {
    bool rejected{};
    try { work(); } catch (const std::exception &) { rejected = true; }
    require(rejected, message);
}
} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "video fixture path required");
        rclcpp::init(argc, argv);
        const std::filesystem::path directory{std::filesystem::temp_directory_path()
            / ("offline-core-" + std::to_string(::getpid()))};
        std::filesystem::create_directory(directory);
        const auto file{directory / "parameters.yaml"};
        { std::ofstream output{file}; output << "drone_tracker_node:\n  ros__parameters:\n    execution.mode: Offline\n"; }
        rclcpp::NodeOptions options{};
        options.use_global_arguments(false).parameter_overrides({
            {"execution.mode", "Offline"}, {"tracker.yolo_interval", 2}, {"offline.video", std::string{argv[1]}},
            {"offline.source_origin_ns", std::int64_t{1000000000}},
            {"offline.output_directory", (directory / "run").string()}});
        auto node{std::make_shared<rclcpp::Node>("offline_configuration_test", options)};
        offline::declareParameters(*node);
        std::string argument{file.string()};
        char program[]{"offline-test"}; char flag[]{"--params-file"};
        char *arguments[]{program, flag, argument.data()};
        const auto config{offline::readConfig(*node, 3, arguments)};
        require(node->get_node_parameters_interface()->get_parameter_overrides().at("tracker.yolo_interval")
                    .get<std::int64_t>() == 2, "Offline consumed the shared tracker override");
        require(config.queue_capacity == 32 && config.diagnostic_mode == "basic", "Offline defaults changed");
        const auto overlay{directory / "launch-overlay.yaml"};
        { std::ofstream output{overlay}; output << "drone_tracker_node:\n  ros__parameters:\n    video_source: ignored\n"; }
        std::string overlay_argument{overlay.string()};
        char *launch_arguments[]{program, flag, argument.data(), flag, overlay_argument.data()};
        require(offline::readConfig(*node, 5, launch_arguments).configuration == std::filesystem::absolute(file),
            "launch-generated overlay replaced the shared Offline configuration path");
        std::cout << "Configuration checks\n" << std::flush;
        { std::ofstream output{file}; output << "offline:\n  video: first\n  video: second\n"; }
        rejects([&] { offline::readConfig(*node, 3, arguments); }, "duplicate keys accepted");
        { std::ofstream output{file}; output << "{}\n"; }
        for (const auto &invalid : std::vector<rclcpp::Parameter>{
            {"offline.unknown", 1}, {"use_history_timestamp", true}, {"offline.control_source", "invalid"},
            {"offline.source_origin_ns", std::int64_t{-1}}, {"offline.queue_capacity", std::int64_t{0}},
            {"offline.video", "/missing/input.mp4"}, {"offline.preparation_timeout_s", -1.0}}) {
            auto bad_options{options}; auto parameters{options.parameter_overrides()};
            parameters.push_back(invalid); bad_options.parameter_overrides(parameters);
            auto bad{std::make_shared<rclcpp::Node>("offline_bad_config", bad_options)};
            offline::declareParameters(*bad);
            rejects([&] { offline::readConfig(*bad, 3, arguments); }, "invalid Offline configuration accepted");
        }
        auto wrong_options{options}; auto wrong_parameters{options.parameter_overrides()};
        wrong_parameters.emplace_back("offline.source_origin_ns", "wrong-type");
        wrong_options.parameter_overrides(wrong_parameters);
        auto wrong{std::make_shared<rclcpp::Node>("offline_wrong_type", wrong_options)};
        rejects([&] { offline::declareParameters(*wrong); }, "wrong Offline type accepted");
        rclcpp::NodeOptions online_options{}; online_options.parameter_overrides({
            {"execution.mode", "Online"}, {"offline.video", "/missing/dormant.mp4"}});
        auto online{std::make_shared<rclcpp::Node>("offline_dormant_test", online_options)};
        offline::declareParameters(*online);
        require(online->get_parameter("execution.mode").as_string() == "Online", "dormant Offline inputs changed Online");
        std::filesystem::create_directory(config.output);
        rejects([&] { offline::readConfig(*node, 3, arguments); }, "existing destination accepted");
        rejects([] { offline::checkedTime(static_cast<__int128>(INT64_MAX) + 1); }, "clock overflow accepted");
        rejects([] { offline::presentationNs(INT64_MAX, 1, 1); }, "presentation conversion overflow accepted");
        rejects([] { offline::validateFrameTime(500, 0); }, "microsecond conversion collision accepted");
        require(offline::presentationNs(3, 1, 60) == 50000000, "rational clock conversion");
        offline::Clock clock{1000000000, 2000000000, 3000000000, 0};
        require(clock.rebase(1095000000) == 2095000000, "message rebase lost offset");
        require(clock.scheduled(100000000) == 3100000000, "monotonic schedule lost offset");
        offline::validateFrameTime(1001, 999);
        const offline::Clock fractional_epoch{0, 1, 0, 0};
        const auto first_stamp{fractional_epoch.frameTimeNs(999)};
        rejects([&] { fractional_epoch.frameTimeNs(1001, first_stamp); },
            "rebasing introduced an accepted microsecond frame collision");
        std::atomic<bool> cancelled{false};
        auto cache{offline::prepareVideo(argv[1], 0, offline::monotonicNs() + 10000000000, cancelled)};
        require(cache.frames.size() == 24 && cache.bytes == 24 * 64 * 48, "cache truncation or byte mismatch");
        require(cache.frames.front().relative_ns >= 1000000000, "nonzero first presentation time lost");
        for (std::size_t index{}; index < cache.frames.size(); ++index) {
            require(cache.frames[index].gray.at<unsigned char>(0, 0) == index, "decoded luminance changed");
        }
        rejects([&] { offline::prepareVideo(argv[1], 0, offline::monotonicNs() - 1, cancelled); }, "expired preparation ran");
        const auto motion{offline::prepareVideo(std::filesystem::path{argv[1]}.parent_path() / "gap.mov",
            1000000000, offline::monotonicNs() + 10000000000, cancelled)};
        require(motion.frames.size() == 3 && motion.frames[0].relative_ns == 1000000000
            && motion.frames[1].relative_ns == 1020000000 && motion.frames[2].relative_ns == 1080000000,
            "Fragmented camera MOV lost the capture gap or replay offset");
        int allocations{};
        rejects([&] { offline::prepareVideo(argv[1], 0, offline::monotonicNs() + 10000000000, cancelled,
            [&](int height, int width) {
                if (++allocations == 23) { throw std::bad_alloc{}; }
                cv::Mat pixels{}; pixels.create(height, width, CV_8UC1); return pixels;
            }); }, "allocation failure silently shortened the cache");
        require(allocations == 23, "allocation failure fixture did not reach the tail");
        allocations = 0;
        rejects([&] { offline::prepareVideo(argv[1], 0, offline::monotonicNs() + 10000000000, cancelled,
            [&](int height, int width) {
                ++allocations;
                cancelled = true;
                cv::Mat pixels{}; pixels.create(height, width, CV_8UC1); return pixels;
            }); }, "preparation ignored cancellation while caching pixels");
        require(allocations == 1, "cancelled preparation kept allocating cached frames");
        cancelled = false;
        for (const char *name : {"duplicate.mkv", "unsupported.mp4", "missing.h264", "changing.ts"}) {
            rejects([&] { offline::prepareVideo(std::filesystem::path{argv[1]}.parent_path() / name,
                0, offline::monotonicNs() + 10000000000, cancelled); }, "invalid video accepted");
        }
        const auto mutable_video{directory / "mutating.mkv"};
        std::filesystem::copy_file(argv[1], mutable_video);
        rejects([&] { offline::prepareVideo(mutable_video, 0, offline::monotonicNs() + 10000000000,
            cancelled, [&](int height, int width) {
                { std::ofstream append{mutable_video, std::ios::app}; append << 'x'; }
                cv::Mat pixels{}; pixels.create(height, width, CV_8UC1); return pixels;
            }); }, "source mutation accepted");
        std::cout << "Cache checks\n" << std::flush;
        auto queue{std::make_shared<offline::FrameQueue>(cache, 4)};
        require(!queue->supply(0, 1), "inactive input admitted");
        queue->open();
        std::thread supplier{[&] {
            for (std::size_t index{1}; index < 24; ++index) {
                queue->supply(index, index + 1);
                std::this_thread::sleep_for(std::chrono::milliseconds{5});
            }
            queue->eof();
        }};
        std::this_thread::sleep_for(std::chrono::milliseconds{388});
        supplier.join();
        require(queue->status().read == 24 && queue->status().enqueued == 4 && queue->status().dropped == 19,
            "blocked consumer paused scheduler or lost queue rejection accounting");
        FrameRef retained{};
        require(queue->take(retained, std::chrono::microseconds{0}), "accepted frame missing");
        const auto view{retained->mapRead()};
        queue->close(); queue->close(); queue.reset();
        require(view && retained->width() == 64, "retained frame lifetime broken by source stop");
        std::cout << "Queue and lifetime checks\n" << std::flush;
        auto parked_queue{std::make_shared<offline::FrameQueue>(cache, 4)};
        offline::MessageSource no_messages{}; offline::RosAdapters adapters{no_messages, *node};
        offline::Clock future{}; future.arm(1000000000, 3600000000000LL);
        offline::Playback parked{cache, no_messages, parked_queue, adapters, future};
        const auto cancel_begin{offline::monotonicNs()};
        parked.start(); parked.stop(); parked.stop(); parked.join();
        require(offline::monotonicNs() - cancel_begin < 200000000 && parked.records().empty(),
            "parked cancellation waited on deadline or supplied an input");
        const auto output{directory / "recorder"}; std::filesystem::create_directory(output);
        offline::OutputRecorder recorder{output, 1024 * 1024};
        auto observer{std::make_shared<offline::Observer>()};
        observer->publication = [&](offline::Publication publication) { recorder.offer(std::move(publication)); };
        vision_msgs::msg::Detection2D bbox{};
        bbox.header.frame_id = "target"; bbox.bbox.size_x = 1; bbox.bbox.size_y = 2;
        offline::capture(observer, bbox, "/fpv/target_bbox", 10, 20, true);
        offline::capture(observer, bbox, "/fpv/target_bbox", 21, 30, false);
        sensor_msgs::msg::Image image{}; image.data.resize(64 * 48);
        offline::capture(observer, image, "/fpv/tracker_image", 31, 40, true);
        const auto status{YAML::Load(recorder.finish().dump())};
        require(status["complete"].as<bool>(), "complete recorder marked incomplete");
        require(status["topics"]["/fpv/target_bbox"]["written"].as<int>() == 2, "failed attempt payload omitted");
        require(status["topics"]["/fpv/tracker_image"]["written"].as<int>() == 1, "enabled image omitted");
        const auto overflow{directory / "overflow"}; std::filesystem::create_directory(overflow);
        offline::OutputRecorder limited{overflow, 1};
        observer->publication = [&](offline::Publication publication) { limited.offer(std::move(publication)); };
        offline::capture(observer, image, "/fpv/tracker_image", 1, 2, true);
        require(!YAML::Load(limited.finish().dump())["complete"].as<bool>(), "queue overflow concealed");
        for (const std::string failure : {"write", "flush", "close"}) {
            const auto failed_path{directory / failure}; std::filesystem::create_directory(failed_path);
            offline::OutputRecorder failed{failed_path, 1024 * 1024, [&](const char *operation) {
                if (failure == operation) { throw std::runtime_error("Injected output " + failure + " failure"); }
            }};
            observer->publication = [&](offline::Publication publication) { failed.offer(std::move(publication)); };
            offline::capture(observer, bbox, "/fpv/target_bbox", 1, 2, true);
            require(!YAML::Load(failed.finish().dump())["complete"].as<bool>(), "disk failure concealed");
        }
        rejects([&] { offline::OutputRecorder failed{directory / "open", 1024, [](const char *) {
            throw std::runtime_error("Injected open failure");
        }}; }, "open failure accepted");
        std::filesystem::remove_all(directory);
        rclcpp::shutdown();
        std::cout << "Offline configuration, clock, luminance/cache, blocked-consumer, ownership, recorder checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n'; rclcpp::shutdown(); return 1;
    }
}
