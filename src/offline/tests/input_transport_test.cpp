#include "offline/message_source.h"
#include "offline/ros_adapters.h"
#include "offline/frame_source.h"
#include "drone_tracker_node.h"
#include "tests/ros_test_support.h"

#include <atomic>
#include <filesystem>
#include <iostream>
#include <thread>
#include <unistd.h>
#include <rosbag2_cpp/writer.hpp>

std::unique_ptr<PlatformFactory> CreatePlatformFactory() {
    throw std::logic_error("Input test must inject its controlled model factory");
}

namespace {
using model_test::require;
class Factory final : public PlatformFactory {
public:
    explicit Factory(std::shared_ptr<offline::FrameQueue> queue) : queue_{std::move(queue)} {}
    PlatformResult<std::unique_ptr<::FrameSource>> createFrameSource(const FrameSourceConfig &) override {
        return {std::make_unique<offline::FrameSource>(queue_)};
    }
    PlatformResult<std::unique_ptr<FrameBuilder>> createFrameBuilder() override {
        return {std::make_unique<ros_test::Builder>()};
    }
    PlatformResult<TrackerComponents> createTrackerComponents(const ModelPaths &) override {
        return {ros_test::components(std::make_shared<ros_test::Trace>())};
    }
private:
    std::shared_ptr<offline::FrameQueue> queue_{};
};
void offlineGimbalReadiness(const std::filesystem::path &directory) {
    const auto bag{directory / "gimbal-bag"};
    rosbag2_cpp::Writer writer{}; writer.open(bag.string());
    sensor_msgs::msg::Imu imu{};
    imu.header.frame_id = "recorded-gimbal"; imu.header.stamp = rclcpp::Time{1000000000};
    imu.orientation.w = 1;
    writer.write(imu, "/fpv/gimbal", rclcpp::Time{1000000000}); writer.close();
    offline::Config config{};
    config.bags = {bag.string()}; config.topics = {"/fpv/gimbal"};
    config.required_topics = {"/fpv/gimbal"}; config.source_origin_ns = 1050000000;
    const auto prepared{offline::prepareMessages(config, 1000000000,
        offline::monotonicNs() + 10000000000)};
    require(prepared.initial.size() == 1 && prepared.initial.front().topic == "/fpv/gimbal",
        "required gimbal initial snapshot missing");
    offline::VideoCache cache{}; cache.width = 100; cache.height = 80;
    auto queue{std::make_shared<offline::FrameQueue>(cache, 4)};
    rclcpp::NodeOptions options{};
    options.arguments({"--ros-args", "-r", "drone_tracker_node:/fpv/gimbal:=/recorded/gimbal",
        "-r", "drone_tracker_node:/fpv/tracker_trigger:=/recorded/gimbal_trigger"});
    options.parameter_overrides({{"execution.mode", "Offline"}, {"video_source", "offline-cache"},
        {"tracker.yolo_engine", "/controlled/yolo.rknn"}, {"tracker.nano_template_backbone", "/controlled/template.rknn"},
        {"tracker.nano_search_backbone", "/controlled/search.rknn"}, {"tracker.nano_head", "/controlled/head.rknn"},
        {"camera.fx", 100.0}, {"camera.fy", 100.0}, {"diagnostics.mode", "off"}, {"tracker.enable_dcf", false}});
    auto observer{std::make_shared<offline::Observer>()};
    std::atomic<std::int64_t> acknowledged{};
    observer->input = [&](const std::string &topic, std::int64_t stamp) {
        if (topic == "/fpv/gimbal") { acknowledged = stamp; }
    };
    auto production{std::make_shared<DroneTrackerNode>(options, std::make_unique<Factory>(queue),
        std::function<std::thread(std::function<void()>)>{}, std::function<void(const char *)>{}, nullptr, observer)};
    offline::RosAdapters adapters{prepared, *production};
    rclcpp::executors::SingleThreadedExecutor executor{};
    executor.add_node(production); executor.add_node(adapters.node);
    const auto deadline{offline::monotonicNs() + 5000000000};
    while (!adapters.ready(config) && offline::monotonicNs() < deadline) {
        executor.spin_once(std::chrono::milliseconds{2});
    }
    require(adapters.ready(config), "Offline gimbal readiness subscription missing");
    offline::Clock clock{1050000000, offline::systemNs(), offline::monotonicNs(), 0};
    adapters.publish(prepared.initial.front(), clock);
    while (!acknowledged && offline::monotonicNs() < deadline) {
        executor.spin_once(std::chrono::milliseconds{2});
    }
    require(acknowledged != 0, "Offline gimbal callback was not invoked");
    const auto expected{clock.rebase(prepared.initial.front().original_ns) / 1000 * 1000};
    if (acknowledged != expected) {
        std::cerr << "Offline gimbal timestamp actual=" << acknowledged.load() << " expected=" << expected << '\n';
    }
    require(acknowledged == expected,
        "Offline gimbal callback did not acknowledge the rebased raw sample");
    production->shutdown(); executor.remove_node(production); production.reset();
}
template<class Work> void rejects(Work work, const char *message) {
    bool rejected{};
    try { work(); } catch (const std::exception &) { rejected = true; }
    require(rejected, message);
}
} // namespace

int main(int argc, char **argv) {
    try {
        rclcpp::init(argc, argv);
        const auto directory{std::filesystem::temp_directory_path() / ("offline-input-" + std::to_string(::getpid()))};
        std::filesystem::create_directory(directory);
        const auto bag{directory / "bag"};
        rosbag2_cpp::Writer writer{}; writer.open(bag.string());
        sensor_msgs::msg::Imu imu{};
        imu.header.frame_id = "recorded-body-imu"; imu.header.stamp = rclcpp::Time{1000000000};
        imu.orientation.w = 1; imu.angular_velocity.x = 1.25; imu.linear_acceleration.z = 9.81;
        imu.orientation_covariance[4] = 0.125;
        writer.write(imu, "/mavros/imu/data", rclcpp::Time{1200000000});
        imu.header.stamp = rclcpp::Time{1100000000};
        writer.write(imu, "/mavros/imu/data", rclcpp::Time{1300000000});
        std_msgs::msg::Header trigger{}; trigger.frame_id = "ON"; trigger.stamp = imu.header.stamp;
        writer.write(trigger, "/fpv/tracker_trigger", rclcpp::Time{1300000000});
        nav_msgs::msg::Odometry odometry{}; odometry.header.stamp = imu.header.stamp; odometry.pose.pose.position.x = 42.5;
        writer.write(odometry, "/fpv/odom", rclcpp::Time{1300000000});
        std_msgs::msg::Int8 unsupported{};
        writer.write(unsupported, "/unsupported", rclcpp::Time{1300000000});
        writer.close();
        offline::Config config{};
        config.bags = {bag.string()}; config.topics = {"/mavros/imu/data"};
        config.required_topics = {};
        config.source_origin_ns = 1050000000;
        auto prepared{offline::prepareMessages(config, 1000000000, offline::monotonicNs() + 10000000000)};
        const std::atomic<bool> cancelled{true};
        rejects([&] { offline::prepareMessages(config, 1000000000,
            offline::monotonicNs() + 10000000000, &cancelled); }, "message preparation ignored cancellation");
        require(prepared.initial.size() == 1 && prepared.messages.size() == 1, "initial/scheduled populations differ");
        require(prepared.messages[0].relative_ns == 50000000 && prepared.messages[0].bag_time_ns == 1300000000,
            "payload and bag timestamp authorities mixed");
        const auto &saved{std::get<sensor_msgs::msg::Imu>(prepared.messages[0].payload)};
        require(saved.angular_velocity.x == 1.25 && saved.linear_acceleration.z == 9.81
            && saved.orientation_covariance[4] == 0.125 && saved.header.frame_id == "recorded-body-imu",
            "typed preparation changed non-time payload");
        config.topics.push_back("/unsupported");
        rejects([&] { offline::prepareMessages(config, 1000000000, offline::monotonicNs() + 10000000000); },
            "unsupported selected message type accepted");
        config.topics = {"/mavros/imu/data"};
        const auto valid_origin{config.source_origin_ns};
        config.topics = {"/mavros/imu/data", "/fpv/tracker_trigger", "/fpv/odom"}; config.control_source = "recorded";
        const auto all_adapters{offline::prepareMessages(config, 1000000000, offline::monotonicNs() + 10000000000)};
        require(all_adapters.messages.size() == 3, "Header/Odometry adapters omitted selected messages");
        require(std::get<nav_msgs::msg::Odometry>(all_adapters.messages.back().payload).pose.pose.position.x == 42.5,
            "Odometry payload changed");
        config.topics = {"/mavros/imu/data"}; config.control_source = "automatic";
        const auto malformed{directory / "malformed"}; rosbag2_cpp::Writer malformed_writer{};
        malformed_writer.open(malformed.string()); imu.header.stamp = rclcpp::Time{0};
        malformed_writer.write(imu, "/mavros/imu/data", rclcpp::Time{1300000000}); malformed_writer.close();
        config.bags = {malformed.string()};
        rejects([&] { offline::prepareMessages(config, 1000000000, offline::monotonicNs() + 10000000000); },
            "malformed required payload timestamp accepted");
        const auto split{directory / "split"}; rosbag2_cpp::Writer split_writer{};
        rosbag2_storage::StorageOptions storage{}; storage.uri = split.string(); storage.storage_id = "sqlite3";
        storage.max_bagfile_size = 86016; split_writer.open(storage);
        for (int index{}; index < 1000; ++index) {
            imu.header.stamp = rclcpp::Time{1000000000LL + index * 1000000LL};
            split_writer.write(imu, "/mavros/imu/data", rclcpp::Time{1000000000LL + index * 1000000LL});
        }
        split_writer.close(); config.bags = {split.string()}; config.source_origin_ns = 1000000000;
        const auto split_source{offline::prepareMessages(config, 2000000000, offline::monotonicNs() + 10000000000)};
        require(split_source.messages.size() == 1000, "split SQLite3 bag lost selected payloads");
        config.bags = {bag.string()}; config.source_origin_ns = valid_origin;
        offline::VideoCache cache{}; cache.width = 100; cache.height = 80;
        auto queue{std::make_shared<offline::FrameQueue>(cache, 4)};
        rclcpp::NodeOptions options{};
        options.arguments({"--ros-args", "-r", "drone_tracker_node:/mavros/imu/data:=/recorded/body_imu",
            "-r", "drone_tracker_node:/fpv/tracker_trigger:=/recorded/trigger",
            "-r", "drone_tracker_node:/fpv/target_bbox:=/recorded/bbox",
            "-r", "drone_tracker_node:/recorded/body_imu:=/wrongly_chained"});
        options.parameter_overrides({{"execution.mode", "Offline"}, {"video_source", "offline-cache"},
            {"tracker.yolo_engine", "/controlled/yolo.rknn"}, {"tracker.nano_template_backbone", "/controlled/template.rknn"},
            {"tracker.nano_search_backbone", "/controlled/search.rknn"}, {"tracker.nano_head", "/controlled/head.rknn"},
            {"camera.fx", 100.0}, {"camera.fy", 100.0}, {"diagnostics.mode", "off"}, {"tracker.enable_dcf", false}});
        auto production{std::make_shared<DroneTrackerNode>(options, std::make_unique<Factory>(queue),
            std::function<std::thread(std::function<void()>)>{}, std::function<void(const char *)>{}, nullptr)};
        offline::RosAdapters adapters{prepared, *production};
        sensor_msgs::msg::Imu received{};
        bool received_payload{};
        auto payload_check{adapters.node->create_subscription<sensor_msgs::msg::Imu>("/recorded/body_imu",
            rclcpp::QoS{10}.best_effort(), [&](sensor_msgs::msg::Imu::SharedPtr message) {
                received = *message; received_payload = true;
            })};
        rclcpp::executors::SingleThreadedExecutor executor{};
        executor.add_node(production); executor.add_node(adapters.node);
        const auto deadline{offline::monotonicNs() + 5000000000};
        while (!adapters.ready(config) && offline::monotonicNs() < deadline) {
            executor.spin_once(std::chrono::milliseconds{2});
        }
        require(adapters.ready(config), "production subscriptions did not discover replay publishers");
        adapters.checkConflicts();
        offline::Clock clock{1050000000, offline::systemNs(), offline::monotonicNs(), 0};
        adapters.publish(prepared.messages.front(), clock);
        while (!received_payload && offline::monotonicNs() < deadline) {
            executor.spin_once(std::chrono::milliseconds{2});
        }
        require(received_payload, "recorded body IMU did not traverse its replay publisher");
        require(received_payload && received.angular_velocity.x == saved.angular_velocity.x
            && received.linear_acceleration.z == saved.linear_acceleration.z
            && received.orientation_covariance == saved.orientation_covariance
            && received.header.frame_id == saved.header.frame_id
            && rclcpp::Time{received.header.stamp}.nanoseconds() == clock.rebase(1100000000),
            "ROS transport changed fields outside the declared timestamp rule");
        adapters.trigger("ON", clock.epoch_ns);
        while (!queue->active() && offline::monotonicNs() < deadline) { executor.spin_once(std::chrono::milliseconds{2}); }
        require(queue->active(), "normal ROS trigger did not open production round");
        adapters.trigger("OFF", clock.epoch_ns + 1);
        while (queue->active() && offline::monotonicNs() < deadline) { executor.spin_once(std::chrono::milliseconds{2}); }
        require(!queue->active(), "normal ROS OFF did not close round gate");
        received_payload = false; adapters.publish(prepared.messages.front(), clock);
        while (!received_payload && offline::monotonicNs() < deadline) { executor.spin_once(std::chrono::milliseconds{2}); }
        require(received_payload && !queue->active(), "late auxiliary callback reopened an ended tracking round");
        adapters.trigger("ON", clock.epoch_ns + 2);
        while (!queue->active() && offline::monotonicNs() < deadline) { executor.spin_once(std::chrono::milliseconds{2}); }
        require(queue->active(), "second recorded ON failed to establish a fresh round");
        adapters.trigger("OFF", clock.epoch_ns + 3);
        while (queue->active() && offline::monotonicNs() < deadline) { executor.spin_once(std::chrono::milliseconds{2}); }
        require(!queue->active(), "second OFF failed");
        auto conflict{adapters.node->create_publisher<sensor_msgs::msg::Imu>("/recorded/body_imu",
            rclcpp::QoS{10}.best_effort())};
        rejects([&] { adapters.checkConflicts(); }, "conflicting input publisher accepted");
        production->shutdown(); executor.remove_node(production); production.reset();
        offlineGimbalReadiness(directory);
        std::filesystem::remove_all(directory); rclcpp::shutdown();
        std::cout << "Typed bag payload, production ROS input/controls/readiness, and conflict checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n'; rclcpp::shutdown(); return 1;
    }
}
