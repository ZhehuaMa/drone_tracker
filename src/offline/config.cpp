#include "config.h"

#include <cmath>
#include <set>
#include <stdexcept>
#include <yaml-cpp/yaml.h>
#include "clock.h"

namespace offline {
namespace {
void uniqueKeys(const YAML::Node &node, const std::string &where) {
    if (node.IsMap()) {
        std::set<std::string> keys{};
        for (const auto &entry : node) {
            const auto key{entry.first.as<std::string>()};
            if (!keys.insert(key).second) { throw std::invalid_argument("Duplicate key: " + where + key); }
            uniqueKeys(entry.second, where + key + ".");
        }
    } else if (node.IsSequence()) {
        for (const auto &entry : node) { uniqueKeys(entry, where); }
    }
}
void uniqueParameters(const YAML::Node &node, const std::string &prefix, std::set<std::string> &names) {
    for (const auto &entry : node) {
        const auto name{prefix + entry.first.as<std::string>()};
        if (entry.second.IsMap()) { uniqueParameters(entry.second, name + ".", names); }
        else if (!names.insert(name).second) {
            throw std::invalid_argument("Duplicate normalized ROS parameter: " + name);
        }
    }
}
bool containsOfflineSettings(const YAML::Node &node) {
    if (!node.IsMap()) { return false; }
    for (const auto &entry : node) {
        const auto name{entry.first.as<std::string>()};
        if (name == "offline" || name.rfind("offline.", 0) == 0 || containsOfflineSettings(entry.second)) { return true; }
    }
    return false;
}
} // namespace

void declareParameters(rclcpp::Node &node) {
    node.declare_parameter<std::string>("execution.mode", "Online");
    node.declare_parameter<std::string>("offline.video", "");
    node.declare_parameter<std::string>("offline.output_directory", "");
    node.declare_parameter<std::vector<std::string>>("offline.bags", std::vector<std::string>{});
    node.declare_parameter<std::vector<std::string>>("offline.input_topics", std::vector<std::string>{});
    node.declare_parameter<std::vector<std::string>>("offline.required_topics", std::vector<std::string>{});
    node.declare_parameter<std::int64_t>("offline.source_origin_ns", -1);
    node.declare_parameter<std::int64_t>("offline.video_time_offset_ns", 0);
    node.declare_parameter<std::string>("offline.control_source", "automatic");
    node.declare_parameter<std::int64_t>("offline.queue_capacity", 32);
    node.declare_parameter<std::int64_t>("offline.output_queue_bytes", 268435456);
    node.declare_parameter<double>("offline.preparation_timeout_s", 300.0);
    node.declare_parameter<double>("offline.cleanup_timeout_s", 30.0);
}

Config readConfig(rclcpp::Node &node, int argc, char **argv) {
    Config result{};
    for (int i{1}; i + 1 < argc; ++i) {
        if (std::string{argv[i]} == "--params-file") {
            const std::filesystem::path file{argv[++i]};
            const auto document{YAML::LoadFile(file.string())};
            uniqueKeys(document, "");
            if (result.configuration.empty() || containsOfflineSettings(document)) { result.configuration = file; }
        }
    }
    if (result.configuration.empty()) { throw std::invalid_argument("Offline requires a shared --params-file"); }
    result.configuration = std::filesystem::absolute(result.configuration);
    const auto document{YAML::LoadFile(result.configuration.string())};
    uniqueKeys(document, "");
    for (const auto &entry : document) {
        const auto parameters{entry.second["ros__parameters"]};
        if (parameters && parameters.IsMap()) {
            std::set<std::string> names{}; uniqueParameters(parameters, "", names);
        }
    }
    const auto &overrides{node.get_node_parameters_interface()->get_parameter_overrides()};
    for (const auto &entry : overrides) {
        if (entry.first.rfind("offline.", 0) == 0 && !node.has_parameter(entry.first)) {
            throw std::invalid_argument("Unknown Offline parameter: " + entry.first);
        }
    }
    for (const char *name : {"use_sim_time", "use_history_timestamp"}) {
        const auto found{overrides.find(name)};
        if (found != overrides.end() && found->second.get<bool>()) {
            throw std::invalid_argument(std::string{name} + " must be false in Offline");
        }
    }
    auto path{[&](const std::string &value) {
        if (value.empty()) { throw std::invalid_argument("Offline path must not be empty"); }
        const std::filesystem::path selected{value};
        return std::filesystem::weakly_canonical(selected.is_absolute() ? selected
            : result.configuration.parent_path() / selected);
    }};
    result.video = path(node.get_parameter("offline.video").as_string());
    result.output = path(node.get_parameter("offline.output_directory").as_string());
    if (!std::filesystem::is_regular_file(result.video)) { throw std::invalid_argument("Video file does not exist"); }
    if (std::filesystem::exists(result.output)) { throw std::invalid_argument("Output directory already exists"); }
    if (result.video.string().rfind(result.output.string() + "/", 0) == 0
        || result.configuration.string().rfind(result.output.string() + "/", 0) == 0) {
        throw std::invalid_argument("Output overlaps an input");
    }
    const auto bags{node.get_parameter("offline.bags").as_string_array()};
    for (const auto &bag : bags) {
        const auto resolved{path(bag)};
        if (!std::filesystem::exists(resolved)) { throw std::invalid_argument("Bag does not exist: " + bag); }
        if (resolved.string().rfind(result.output.string() + "/", 0) == 0
            || result.output.string().rfind(resolved.string() + "/", 0) == 0) {
            throw std::invalid_argument("Output overlaps a bag");
        }
        result.bags.push_back(resolved.string());
    }
    result.topics = node.get_parameter("offline.input_topics").as_string_array();
    result.required_topics = node.get_parameter("offline.required_topics").as_string_array();
    std::set<std::string> topics{};
    for (const auto &topic : result.topics) {
        if (topic.empty() || topic.front() != '/' || !topics.insert(topic).second) {
            throw std::invalid_argument("Input topics must be distinct absolute names");
        }
        if (topic == "/fpv/target_bbox" || topic == "/fpv/target_los" || topic == "/fpv/tracker_state"
            || topic == "/fpv/tracker_image" || topic == "/mavros/statustext/send") {
            throw std::invalid_argument("Historical output selected as input: " + topic);
        }
    }
    for (const auto &topic : result.required_topics) {
        if (!topics.count(topic)) { throw std::invalid_argument("Required topic is not selected: " + topic); }
    }
    result.control_source = node.get_parameter("offline.control_source").as_string();
    const bool trigger{topics.count("/fpv/tracker_trigger") != 0};
    if ((result.control_source != "automatic" && result.control_source != "recorded")
        || trigger != (result.control_source == "recorded")) {
        throw std::invalid_argument("Choose either automatic controls or the recorded trigger input");
    }
    result.source_origin_ns = node.get_parameter("offline.source_origin_ns").as_int();
    result.video_time_offset_ns = node.get_parameter("offline.video_time_offset_ns").as_int();
    if (result.source_origin_ns < 0) { throw std::invalid_argument("Explicit offline.source_origin_ns alignment required"); }
    const auto capacity{node.get_parameter("offline.queue_capacity").as_int()};
    const auto bytes{node.get_parameter("offline.output_queue_bytes").as_int()};
    if (capacity <= 0 || bytes <= 0) { throw std::invalid_argument("Queue bounds must be positive"); }
    result.queue_capacity = static_cast<std::size_t>(capacity);
    result.output_queue_bytes = static_cast<std::size_t>(bytes);
    result.preparation_timeout_s = node.get_parameter("offline.preparation_timeout_s").as_double();
    result.cleanup_timeout_s = node.get_parameter("offline.cleanup_timeout_s").as_double();
    for (const double budget : {result.preparation_timeout_s, result.cleanup_timeout_s}) {
        const double maximum{static_cast<double>(INT64_MAX - monotonicNs()) / 1000000000};
        if (!std::isfinite(budget) || budget <= 0 || budget >= maximum) {
            throw std::invalid_argument("Finite positive timeout within the supported clock range required");
        }
    }
    const auto mode{overrides.find("diagnostics.mode")};
    if (mode != overrides.end()) { result.diagnostic_mode = mode->second.get<std::string>(); }
    if (result.diagnostic_mode != "basic" && result.diagnostic_mode != "detail") {
        throw std::invalid_argument("Offline diagnostics.mode must be basic or detail");
    }
    return result;
}
} // namespace offline
