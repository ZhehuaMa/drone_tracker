#include "drone_tracker_node.h"
#include "platform/cpu_affinity.h"
#include "diagnostics/measurement.h"

#include <cstdlib>
#include <iostream>
#include <string>
#ifdef DRONE_TRACKER_RK3576
#include "offline/config.h"
#include <unistd.h>
#endif

int main(int argc, char *argv[]) {
#ifdef DRONE_TRACKER_RK3576
    if (argc == 2 && std::string{argv[1]} == "--diagnostic-protocol-version") {
        const char *capabilities{std::getenv("DRONE_TRACKER_RELEASE_CAPABILITIES")};
        if (capabilities && std::string{capabilities} == "1") {
            // Reuse an old safe inspection exit: unsupported probes must never start devices.
            std::cout << "{\"diagnostic_protocol_version\":" << diagnostics::FORMAT_VERSION
                      << ",\"topic_recording_affinity\":1}\n";
        } else {
            std::cout << diagnostics::FORMAT_VERSION << '\n';
        }
        return 0;
    }
#endif
    int result{0};
    const char *measurement_directory{std::getenv("DRONE_TRACKER_ACCEPTANCE_DIRECTORY")};
    std::unique_ptr<diagnostics::Measurement> measurements{};
    if (measurement_directory) {
        measurements = std::make_unique<diagnostics::Measurement>();
        diagnostics::measurement = measurements.get();
    }
    try {
        cpu_affinity::apply(cpu_affinity::Role::RosTransport);
        rclcpp::init(argc, argv);
#ifdef DRONE_TRACKER_RK3576
        {
            auto selection{std::make_shared<rclcpp::Node>("drone_tracker_node")};
            try { offline::declareParameters(*selection); }
            catch (const std::exception &error) {
                std::cerr << "Execution configuration: " << error.what() << '\n';
                rclcpp::shutdown(); return 2;
            }
            const auto mode{selection->get_parameter("execution.mode").as_string()};
            if (mode != "Online" && mode != "Offline") {
                std::cerr << "execution.mode must be Online or Offline\n";
                rclcpp::shutdown(); return 2;
            }
            if (mode == "Offline") {
                offline::Config config{};
                try { config = offline::readConfig(*selection, argc, argv); }
                catch (const std::exception &error) {
                    std::cerr << "Offline configuration: " << error.what() << '\n';
                    rclcpp::shutdown(); return 2;
                }
                selection.reset();
                rclcpp::shutdown();
                // Each execution owns an isolated ROS domain. Conflicts are still checked after discovery.
                const auto domain{std::to_string(1 + (::getpid() % 200))};
                ::setenv("ROS_DOMAIN_ID", domain.c_str(), 1);
                ::setenv("ROS_LOCALHOST_ONLY", "1", 1);
                rclcpp::init(argc, argv);
                const int status{offline::run(config)};
                rclcpp::shutdown();
                return status;
            }
        }
#endif
        auto node{std::make_shared<DroneTrackerNode>()};
        cpu_affinity::initializeControl();
        node->startService();
        rclcpp::executors::SingleThreadedExecutor executor{};
        executor.add_node(node);
        while (rclcpp::ok()) {
            executor.spin_once(std::chrono::milliseconds{100});
            if (node->serviceFailed()) { throw std::runtime_error(node->serviceFailure()); }
        }
        node->shutdown();
        if (node->serviceFailed()) { throw std::runtime_error(node->serviceFailure()); }
    } catch (const std::exception &error) {
        std::cerr << "drone_tracker initialization/execution failed: " << error.what() << '\n';
        result = 1;
    }
    rclcpp::shutdown();
    if (measurement_directory) {
        try { diagnostics::exportMeasurement(measurement_directory); }
        catch (const std::exception &error) { std::cerr << error.what() << '\n'; result = 1; }
        diagnostics::measurement = nullptr;
    }
    return result;
}
