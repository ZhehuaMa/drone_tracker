#ifndef DRONE_OFFLINE_CONFIG_H
#define DRONE_OFFLINE_CONFIG_H

#include <filesystem>
#include <string>
#include <vector>
#include <rclcpp/rclcpp.hpp>

namespace offline {
/** @brief Shared-file execution settings; model and algorithm parameters stay on the production node. */
struct Config {
    std::filesystem::path video{}, output{}, configuration{};
    std::vector<std::string> bags{}, topics{}, required_topics{};
    std::string control_source{"automatic"}, diagnostic_mode{"basic"};
    std::int64_t source_origin_ns{}, video_time_offset_ns{};
    std::size_t queue_capacity{32}, output_queue_bytes{268435456};
    double preparation_timeout_s{300}, cleanup_timeout_s{30};
};
/** @brief Declare the common mode and Offline fields without accessing input files. */
void declareParameters(rclcpp::Node &node);
/** @brief Validate one Offline request before creating a model or device. */
Config readConfig(rclcpp::Node &node, int argc, char **argv);
/** @brief Dispatch after rclcpp initialization and before production hardware construction. */
int run(const Config &config, const rclcpp::NodeOptions &options = rclcpp::NodeOptions{});
} // namespace offline
#endif // DRONE_OFFLINE_CONFIG_H
