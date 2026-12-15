#ifndef DRONE_OFFLINE_MESSAGE_SOURCE_H
#define DRONE_OFFLINE_MESSAGE_SOURCE_H

#include <atomic>
#include <variant>
#include <sensor_msgs/msg/imu.hpp>
#include <nav_msgs/msg/odometry.hpp>
#include <std_msgs/msg/header.hpp>

#include "config.h"
#include "records.h"

namespace offline {
using InputPayload = std::variant<sensor_msgs::msg::Imu, nav_msgs::msg::Odometry, std_msgs::msg::Header>;
struct InputMessage {
    std::string topic{}, type{};
    std::uint64_t bag_index{}, message_index{};
    std::int64_t original_ns{}, bag_time_ns{}, relative_ns{};
    InputPayload payload{};
    bool initial{};
};
struct MessageSource {
    std::vector<InputMessage> messages{}, initial{};
    std::map<std::string, std::string> types{};
    Json files{Json::Array{}}, optional_missing{Json::Array{}};
};
/** @brief Decode selected SQLite3 bag streams with explicit per-type header rules. */
MessageSource prepareMessages(const Config &config, std::int64_t ending_ns, std::int64_t deadline_ns,
                              const std::atomic<bool> *cancelled = nullptr);
} // namespace offline
#endif // DRONE_OFFLINE_MESSAGE_SOURCE_H
