#ifndef DRONE_OFFLINE_OBSERVER_H
#define DRONE_OFFLINE_OBSERVER_H

#include <functional>
#include <array>
#include <chrono>
#include <type_traits>
#include <memory>
#include <string>

#include <rclcpp/rclcpp.hpp>
#include <rclcpp/serialization.hpp>
#include <rosidl_runtime_cpp/traits.hpp>
#include <vision_msgs/msg/detection2_d.hpp>
#include <geometry_msgs/msg/twist_stamped.hpp>

#include "diagnostics/event.h"

namespace offline {
/** @brief Actual publication payload and call boundaries; this does not imply subscriber delivery. */
struct Publication {
    std::string topic{}, type{};
    std::shared_ptr<rclcpp::SerializedMessage> payload{};
    diagnostics::Event identity{};
    std::uint64_t start_ns{}, end_ns{};
    std::int64_t stamp_ns{};
    bool success{}, control{};
    bool has_observation{}, valid{};
    std::array<double, 4> observation{};
};

/** @brief Optional orchestration evidence. Callbacks must not wait for storage. */
struct Observer {
    std::function<void(Publication)> publication{};
    std::function<void(const std::string &, std::int64_t)> input{};
    std::function<void(const std::string &)> failure{};
};

/** @brief Serialize the actual object after its publication call for an asynchronous sink. */
template<class Message>
void capture(const std::shared_ptr<Observer> &observer, const Message &message, const std::string &topic,
             std::uint64_t start_ns, std::uint64_t end_ns, bool success,
             diagnostics::Event identity = {}, bool control = false, std::int64_t stamp_ns = 0) noexcept {
    if (!observer || !observer->publication) { return; }
    try {
        auto payload{std::make_shared<rclcpp::SerializedMessage>()};
        rclcpp::Serialization<Message> serializer{};
        serializer.serialize_message(&message, payload.get());
        Publication record{topic, rosidl_generator_traits::name<Message>(), std::move(payload),
            identity, start_ns, end_ns, stamp_ns, success, control};
        if constexpr (std::is_same_v<Message, vision_msgs::msg::Detection2D>) {
            record.has_observation = true; record.valid = !message.header.frame_id.empty();
            record.observation = {message.bbox.center.position.x, message.bbox.center.position.y,
                message.bbox.size_x, message.bbox.size_y};
        } else if constexpr (std::is_same_v<Message, geometry_msgs::msg::TwistStamped>) {
            record.has_observation = true; record.valid = !message.header.frame_id.empty();
            record.observation = {message.twist.linear.y, message.twist.linear.z,
                message.twist.angular.y, message.twist.angular.z};
        }
        observer->publication(std::move(record));
    } catch (const std::exception &error) {
        if (observer->failure) { observer->failure(error.what()); }
    }
}

/** @brief Preserve the normal call result while observing state, image, and status publications. */
template<class Publisher, class Message>
void publish(const std::shared_ptr<Observer> &observer, Publisher &publisher, const Message &message) {
    const auto clock{[] {
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }};
    const auto start{clock()};
    try { publisher->publish(message); }
    catch (...) {
        capture(observer, message, publisher->get_topic_name(), start, clock(), false);
        throw;
    }
    capture(observer, message, publisher->get_topic_name(), start, clock(), true);
}
} // namespace offline
#endif // DRONE_OFFLINE_OBSERVER_H
