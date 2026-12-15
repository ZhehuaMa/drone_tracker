#include "message_source.h"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <rosbag2_cpp/reader.hpp>
#include <rclcpp/serialization.hpp>

#include "clock.h"
#include "platform/file_identity.h"

namespace offline {
namespace {
template<class Message>
Message decode(const rosbag2_storage::SerializedBagMessage &record) {
    rclcpp::SerializedMessage bytes{*record.serialized_data};
    rclcpp::Serialization<Message> serializer{};
    Message message{};
    serializer.deserialize_message(&bytes, &message);
    return message;
}
std_msgs::msg::Header &header(InputPayload &payload) {
    return std::visit([](auto &message) -> std_msgs::msg::Header & {
        if constexpr (std::is_same_v<std::decay_t<decltype(message)>, std_msgs::msg::Header>) { return message; }
        else { return message.header; }
    }, payload);
}
} // namespace

MessageSource prepareMessages(const Config &config, std::int64_t ending_ns, std::int64_t deadline_ns,
                              const std::atomic<bool> *cancelled) {
    MessageSource result{};
    const std::set<std::string> selected{config.topics.begin(), config.topics.end()};
    std::map<std::string, InputMessage> snapshots{};
    for (std::size_t bag_index{}; bag_index < config.bags.size(); ++bag_index) {
        if (cancelled && cancelled->load()) { throw std::runtime_error("Preparation cancelled reading messages"); }
        const std::filesystem::path source{config.bags[bag_index]};
        std::map<std::string, std::string> hashes{};
        if (std::filesystem::is_directory(source)) {
            for (const auto &file : std::filesystem::recursive_directory_iterator(source)) {
                if (file.is_regular_file() && (file.path().extension() == ".db3"
                    || file.path().filename() == "metadata.yaml")) {
                    hashes[file.path().string()] = recordingFileIdentity(file.path().string());
                }
            }
        } else { hashes[source.string()] = recordingFileIdentity(source.string()); }
        rosbag2_cpp::Reader reader{};
        rosbag2_storage::StorageOptions options{};
        options.uri = source.string(); options.storage_id = "sqlite3";
        reader.open(options, {"cdr", "cdr"});
        std::map<std::string, std::string> types{};
        for (const auto &entry : reader.get_all_topics_and_types()) {
            if (!selected.count(entry.name)) { continue; }
            if (entry.serialization_format != "cdr") { throw std::runtime_error("Selected input is not CDR"); }
            if (entry.type != "sensor_msgs/msg/Imu" && entry.type != "nav_msgs/msg/Odometry"
                && entry.type != "std_msgs/msg/Header") {
                throw std::runtime_error("Unsupported input adapter: " + entry.name + " " + entry.type);
            }
            if (entry.type == "std_msgs/msg/Header" && entry.name != "/fpv/tracker_trigger") {
                throw std::runtime_error("Header adapter is reserved for selected tracker controls");
            }
            if (result.types.count(entry.name) && result.types.at(entry.name) != entry.type) {
                throw std::runtime_error("Conflicting topic types across bags");
            }
            types[entry.name] = entry.type;
            result.types[entry.name] = entry.type;
        }
        std::uint64_t index{};
        while (reader.has_next()) {
            if (cancelled && cancelled->load()) { throw std::runtime_error("Preparation cancelled reading messages"); }
            if (monotonicNs() >= deadline_ns) { throw std::runtime_error("Preparation timeout reading messages"); }
            const auto record{reader.read_next()};
            ++index;
            const auto found{types.find(record->topic_name)};
            if (found == types.end()) { continue; }
            InputMessage message{};
            message.topic = record->topic_name; message.type = found->second;
            message.bag_index = bag_index; message.message_index = index; message.bag_time_ns = record->time_stamp;
            if (message.type == "sensor_msgs/msg/Imu") { message.payload = decode<sensor_msgs::msg::Imu>(*record); }
            else if (message.type == "nav_msgs/msg/Odometry") { message.payload = decode<nav_msgs::msg::Odometry>(*record); }
            else { message.payload = decode<std_msgs::msg::Header>(*record); }
            const auto &stamp{header(message.payload).stamp};
            if (stamp.sec < 0 || stamp.nanosec >= 1000000000U) {
                throw std::runtime_error("Invalid selected payload timestamp: " + message.topic);
            }
            message.original_ns = static_cast<std::int64_t>(stamp.sec) * 1000000000 + stamp.nanosec;
            if (message.original_ns <= 0) { throw std::runtime_error("Missing selected payload timestamp"); }
            message.relative_ns = checkedTime(static_cast<__int128>(message.original_ns) - config.source_origin_ns);
            if (const auto *imu{std::get_if<sensor_msgs::msg::Imu>(&message.payload)}) {
                if (message.topic == "/fpv/gimbal") {
                    const auto &q{imu->orientation};
                    const double norm{q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w};
                    if (!std::isfinite(norm) || norm <= 0) { throw std::runtime_error("Invalid gimbal quaternion"); }
                }
            }
            if (message.relative_ns <= 0 && message.type != "std_msgs/msg/Header") {
                const auto old{snapshots.find(message.topic)};
                if (old == snapshots.end() || old->second.original_ns <= message.original_ns) {
                    snapshots[message.topic] = message;
                }
            }
            if (message.relative_ns >= 0 && message.relative_ns <= ending_ns) {
                result.messages.push_back(std::move(message));
            }
        }
        reader.close();
        for (const auto &file : hashes) {
            if (recordingFileIdentity(file.first) != file.second) { throw std::runtime_error("Bag changed during preparation"); }
            result.files.push(Json{{"path", file.first}, {"sha256", file.second}});
        }
    }
    for (const auto &topic : config.required_topics) {
        if (!result.types.count(topic)) { throw std::runtime_error("Required input missing: " + topic); }
        if (topic != "/fpv/gimbal" && topic != "/fpv/tracker_trigger") {
            throw std::runtime_error("Required topic has no production callback acknowledgment: " + topic);
        }
        if (topic == "/fpv/gimbal" && !snapshots.count(topic)) {
            throw std::runtime_error("Required gimbal has no actual initial sample at or before source origin");
        }
    }
    for (const auto &topic : config.topics) {
        if (!result.types.count(topic)) { result.optional_missing.push(topic); }
    }
    for (auto &entry : snapshots) {
        entry.second.initial = true;
        result.initial.push_back(std::move(entry.second));
    }
    std::stable_sort(result.messages.begin(), result.messages.end(), [](const auto &left, const auto &right) {
        return std::tie(left.relative_ns, left.bag_index, left.message_index)
            < std::tie(right.relative_ns, right.bag_index, right.message_index);
    });
    return result;
}
} // namespace offline
