#include "drone_tracker_node.h"
#include "ros_test_support.h"

#include <iostream>

std::unique_ptr<PlatformFactory> CreatePlatformFactory() { throw std::logic_error("Inject test factory"); }
struct DroneTrackerNodeTestAccess {
    static CameraIntrinsics intrinsics(const DroneTrackerNode &node) { return node.cam_intrinsics_; }
};
namespace {
using model_test::require;
struct SourceState {
    bool size_valid{true};
    int width{640}, height{640}, destroyed{}, starts{};
};
class Source final : public FrameSource {
public:
    explicit Source(std::shared_ptr<SourceState> state) : state_{std::move(state)} {}
    ~Source() override { ++state_->destroyed; }
    bool start() override { throw std::logic_error("Configuration test must not start capture"); }
    bool stop() override { return true; }
    bool isRunning() const override { return false; }
    bool getImageSize(int &w, int &h) const override { w = state_->width; h = state_->height; return state_->size_valid; }
    bool waitFrame(FrameRef &, std::chrono::microseconds) override { return false; }
    bool tryFrame(FrameRef &) override { return false; }
    void configureRecording(bool, const std::string &, const std::string &) override {}
private:
    std::shared_ptr<SourceState> state_;
};
class Factory final : public PlatformFactory {
public:
    explicit Factory(std::shared_ptr<ModelPaths> paths, std::shared_ptr<SourceState> state = std::make_shared<SourceState>())
        : paths_{std::move(paths)}, state_{std::move(state)} {}
    PlatformResult<std::unique_ptr<FrameSource>> createFrameSource(const FrameSourceConfig &) override {
        return {std::make_unique<Source>(state_)};
    }
    PlatformResult<std::unique_ptr<FrameBuilder>> createFrameBuilder() override { return {}; }
    PlatformResult<TrackerComponents> createTrackerComponents(const ModelPaths &paths) override {
        *paths_ = paths;
        return {ros_test::components(std::make_shared<ros_test::Trace>())};
    }
private:
    std::shared_ptr<ModelPaths> paths_;
    std::shared_ptr<SourceState> state_;
};
} // namespace
int main(int argc, char **argv) {
    rclcpp::init(argc, argv);
    try {
        auto paths{std::make_shared<ModelPaths>()};
        {
            DroneTrackerNode node{rclcpp::NodeOptions{}.parameter_overrides({{"video_source", "video0"}}), std::make_unique<Factory>(paths)};
            require(paths->yolo.find("/models/drone_int8.engine") != std::string::npos, "Jetson YOLO default changed");
            require(paths->backbone.find("/models/nanotrackv3_backbone_int8.engine") != std::string::npos,
                "Jetson backbone default changed");
            require(paths->head.find("/models/nanotrack_head_int8.engine") != std::string::npos, "Jetson head default changed");
            require(paths->template_backbone.empty() && paths->search_backbone.empty(), "Jetson split default changed");
        }
        rclcpp::NodeOptions absolute{};
        absolute.parameter_overrides({{"video_source", "video0"}, {"tracker.yolo_engine", "/outside/yolo.engine"}});
        { DroneTrackerNode node{absolute, std::make_unique<Factory>(paths)}; }
        require(paths->yolo == "/outside/yolo.engine", "Jetson absolute path prefixed");
        {
            rclcpp::NodeOptions unsupported_recording{};
            unsupported_recording.parameter_overrides({{"video_source", "video0"}, {"recording.enabled", true}});
            bool rejected{};
            try { DroneTrackerNode node{unsupported_recording, std::make_unique<Factory>(paths)}; }
            catch (const std::invalid_argument &error) {
                rejected = std::string{error.what()}.find("Independent recording requires RK3576") != std::string::npos;
            }
            require(rejected, "Jetson accepted RK3576-only independent recording");
        }
        rclcpp::NodeOptions physical{};
        physical.parameter_overrides({{"video_source", "recorded.mjpeg"}, {"mv_camera.focal_length_mm", 4.0},
            {"mv_camera.pixel_size_um", 3.0}, {"mv_camera.width_px", 1920}, {"mv_camera.height_px", 1200}});
        {
            DroneTrackerNode node{physical, std::make_unique<Factory>(paths)};
            const auto camera{DroneTrackerNodeTestAccess::intrinsics(node)};
            require(std::abs(camera.fx - 4000.0 / 9) < 1e-10 && std::abs(camera.fy - 6400.0 / 9) < 1e-10
                && camera.px == 320 && camera.py == 320, "Jetson shared video geometry differs");
            const auto result{node.set_parameter({"mv_camera.focal_length_mm", 8.0})};
            require(!result.successful && result.reason.find("restart") != std::string::npos,
                "Jetson lens changed at runtime");
        }
        auto values{physical.parameter_overrides()}; values.emplace_back("camera.fx", 900.1234567890123);
        physical.parameter_overrides(values);
        {
            DroneTrackerNode node{physical, std::make_unique<Factory>(paths)};
            require(DroneTrackerNodeTestAccess::intrinsics(node).fx == 900.1234567890123,
                "Jetson ignored or rescaled explicit focal override");
        }
        for (const auto &invalid : std::vector<rclcpp::Parameter>{{"camera.fx", 0.0},
                 {"camera.fx", std::numeric_limits<double>::quiet_NaN()}, {"camera.fx", "wrong type"},
                 {"camera.cx", 320.0}, {"camera.cy", 320.0}}) {
            bool rejected{};
            auto config{rclcpp::NodeOptions{}.parameter_overrides({{"video_source", "video0"}, invalid})};
            try { DroneTrackerNode node{config, std::make_unique<Factory>(paths)}; }
            catch (const std::exception &error) {
                rejected = std::string{error.what()}.find(invalid.get_name()) != std::string::npos;
            }
            require(rejected, "Jetson accepted invalid focal or retired center");
        }
        {
            auto state{std::make_shared<SourceState>()}; state->size_valid = false;
            bool rejected{};
            try { DroneTrackerNode node{physical, std::make_unique<Factory>(paths, state)}; }
            catch (const std::invalid_argument &) { rejected = true; }
            require(rejected && state->destroyed == 1, "Jetson failed size-query cleanup");
        }
        rclcpp::NodeOptions mixed{};
        mixed.parameter_overrides({{"video_source", "video0"}, {"tracker.nano_template_backbone", "invalid"}});
        bool rejected{false};
        try { DroneTrackerNode node{mixed, std::make_unique<Factory>(paths)}; }
        catch (const std::invalid_argument &) { rejected = true; }
        require(rejected, "Jetson split paths accepted");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        rclcpp::shutdown();
        return 1;
    }
    rclcpp::shutdown();
}
