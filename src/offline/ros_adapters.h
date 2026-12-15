#ifndef DRONE_OFFLINE_ROS_ADAPTERS_H
#define DRONE_OFFLINE_ROS_ADAPTERS_H

#include "clock.h"
#include "message_source.h"

namespace offline {
/** @brief Typed ROS input publishers; production callbacks remain the only consumer path. */
class RosAdapters {
public:
    RosAdapters(const MessageSource &source, rclcpp::Node &production);
    void publish(const InputMessage &message, const Clock &clock);
    void trigger(const std::string &command, std::int64_t stamp_ns);
    bool ready(const Config &config) const;
    void checkConflicts() const;
    Json topics() const;
    rclcpp::Node::SharedPtr node{};
private:
    using Publisher = std::variant<rclcpp::Publisher<sensor_msgs::msg::Imu>::SharedPtr,
        rclcpp::Publisher<nav_msgs::msg::Odometry>::SharedPtr, rclcpp::Publisher<std_msgs::msg::Header>::SharedPtr>;
    std::map<std::string, Publisher> publishers_{};
    rclcpp::Publisher<std_msgs::msg::Header>::SharedPtr trigger_{};
    std::vector<std::string> output_topics_{};
};
} // namespace offline
#endif // DRONE_OFFLINE_ROS_ADAPTERS_H
