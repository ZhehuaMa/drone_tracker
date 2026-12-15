#include "ros_adapters.h"

#include <limits>
#include <stdexcept>

namespace offline {
namespace {
builtin_interfaces::msg::Time rosTime(std::int64_t ns) {
    if (ns < 0 || ns / 1000000000 > std::numeric_limits<std::int32_t>::max()) {
        throw std::overflow_error("Rebased ROS stamp outside supported range");
    }
    return static_cast<builtin_interfaces::msg::Time>(rclcpp::Time{ns});
}
} // namespace

RosAdapters::RosAdapters(const MessageSource &source, rclcpp::Node &production) {
    // Resolve through production once. Named remaps belong to that node; applying them twice can chain rules.
    rclcpp::NodeOptions options{};
    options.context(production.get_node_base_interface()->get_context()).use_global_arguments(false);
    node = std::make_shared<rclcpp::Node>("offline_inputs", options);
    const auto resolve{[&](const std::string &topic) {
        return production.get_node_topics_interface()->resolve_topic_name(topic);
    }};
    const auto sensor_policy{rclcpp::QoS{rclcpp::KeepLast{100}}.best_effort()};
    for (const auto &entry : source.types) {
        const auto topic{resolve(entry.first)};
        if (entry.second == "sensor_msgs/msg/Imu") {
            publishers_[entry.first] = node->create_publisher<sensor_msgs::msg::Imu>(topic, sensor_policy);
        } else if (entry.second == "nav_msgs/msg/Odometry") {
            publishers_[entry.first] = node->create_publisher<nav_msgs::msg::Odometry>(topic, sensor_policy);
        } else {
            trigger_ = node->create_publisher<std_msgs::msg::Header>(topic,
                rclcpp::QoS{rclcpp::KeepLast{1}}.best_effort());
            publishers_[entry.first] = trigger_;
        }
    }
    if (!trigger_) {
        trigger_ = node->create_publisher<std_msgs::msg::Header>(resolve("/fpv/tracker_trigger"),
            rclcpp::QoS{rclcpp::KeepLast{1}}.best_effort());
    }
    for (const char *topic : {"/fpv/target_bbox", "/fpv/target_los", "/fpv/tracker_image",
                             "/fpv/tracker_state", "/mavros/statustext/send"}) {
        output_topics_.push_back(resolve(topic));
    }
}
void RosAdapters::publish(const InputMessage &message, const Clock &clock) {
    const auto stamp{rosTime(clock.rebase(message.original_ns))};
    std::visit([&](const auto &original) {
        using Message = std::decay_t<decltype(original)>;
        auto copy{original};
        if constexpr (std::is_same_v<Message, std_msgs::msg::Header>) { copy.stamp = stamp; }
        else { copy.header.stamp = stamp; }
        std::get<typename rclcpp::Publisher<Message>::SharedPtr>(publishers_.at(message.topic))->publish(copy);
    }, message.payload);
}
void RosAdapters::trigger(const std::string &command, std::int64_t stamp_ns) {
    std_msgs::msg::Header message{};
    message.stamp = rosTime(stamp_ns); message.frame_id = command;
    trigger_->publish(message);
}
bool RosAdapters::ready(const Config &config) const {
    if (trigger_->get_subscription_count() == 0) { return false; }
    for (const auto &topic : config.required_topics) {
        if (!std::visit([](const auto &publisher) { return publisher->get_subscription_count() > 0; },
            publishers_.at(topic))) { return false; }
    }
    return true;
}
void RosAdapters::checkConflicts() const {
    for (const auto &entry : publishers_) {
        std::visit([&](const auto &publisher) {
            if (node->count_publishers(publisher->get_topic_name()) != 1) {
                throw std::runtime_error("Conflicting input publisher: " + entry.first);
            }
        }, entry.second);
    }
    if (node->count_publishers(trigger_->get_topic_name()) != 1) {
        throw std::runtime_error("Conflicting tracker trigger publisher");
    }
    for (const auto &topic : output_topics_) {
        if (node->count_publishers(topic) > 1) {
            throw std::runtime_error("Conflicting output publisher: " + topic);
        }
    }
}
Json RosAdapters::topics() const {
    Json result{Json::Array{}};
    for (const auto &entry : publishers_) {
        std::visit([&](const auto &publisher) {
            result.push(Json{{"source_topic", entry.first}, {"resolved_topic", publisher->get_topic_name()},
                {"reliability", "best_effort"}, {"depth", entry.first == "/fpv/tracker_trigger" ? 1 : 100},
                {"timestamp_fields", "header.stamp (Header: stamp)"}});
        }, entry.second);
    }
    return result;
}
} // namespace offline
