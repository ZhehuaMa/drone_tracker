#include "config.h"

#include <atomic>
#include <condition_variable>
#include <csignal>
#include <fstream>
#include <iostream>
#include <thread>
#include <dlfcn.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <yaml-cpp/yaml.h>

#include "clock.h"
#include "diagnostics.h"
#include "drone_tracker_node.h"
#include "output_recorder.h"
#include "platform/file_identity.h"
#include "playback.h"

#ifndef DRONE_OFFLINE_SOURCE_REVISION
#define DRONE_OFFLINE_SOURCE_REVISION "unknown"
#endif

namespace offline {
namespace {
class Factory final : public PlatformFactory {
public:
    explicit Factory(std::shared_ptr<FrameQueue> queue, Json &models)
        : queue_{std::move(queue)}, models_{models}, production_{CreatePlatformFactory()} {}
    PlatformResult<std::unique_ptr<::FrameSource>> createFrameSource(const FrameSourceConfig &) override {
        return {std::make_unique<offline::FrameSource>(queue_)};
    }
    PlatformResult<std::unique_ptr<FrameBuilder>> createFrameBuilder() override {
        return production_->createFrameBuilder();
    }
    PlatformResult<TrackerComponents> createTrackerComponents(const ModelPaths &paths) override {
        const std::map<std::string, std::string> selected{{"tracker.yolo_engine", paths.yolo},
            {"tracker.nano_template_backbone", paths.template_backbone},
            {"tracker.nano_search_backbone", paths.search_backbone}, {"tracker.nano_head", paths.head}};
        for (const auto &model : selected) {
            models_[model.first] = Json{{"path", model.second}, {"sha256", recordingFileIdentity(model.second)}};
        }
        auto result{production_->createTrackerComponents(paths)};
        const auto frozen{YAML::Load(models_.dump())};
        for (const auto &model : selected) {
            if (recordingFileIdentity(model.second) != frozen[model.first]["sha256"].as<std::string>()) {
                throw std::runtime_error("Model changed while loading: " + model.first);
            }
        }
        return result;
    }
private:
    std::shared_ptr<FrameQueue> queue_{};
    Json &models_;
    std::unique_ptr<PlatformFactory> production_{};
};

/** @brief A fatal budget expiry retains incomplete evidence instead of releasing live device storage. */
class Budget {
public:
    Budget(std::filesystem::path output, std::string phase, double seconds, std::atomic<int> &child)
        : worker_{[this, output = std::move(output), phase = std::move(phase), seconds, &child] {
            std::unique_lock<std::mutex> lock{mutex_};
            if (changed_.wait_for(lock, std::chrono::duration<double>{seconds}, [this] { return done_; })) { return; }
            const int pid{child.load()};
            if (pid > 0) { ::kill(pid, SIGKILL); }
            try {
                std::string original_reason{};
                const auto ending{output / "ending.json"};
                if (std::filesystem::exists(ending)) {
                    original_reason = YAML::LoadFile(ending.string())["reason"].as<std::string>();
                }
                const bool interrupted{!rclcpp::ok()};
                writeRecord(output / "completion.json", Json{{"schema_version", 1}, {"complete", false},
                    {"state", interrupted ? "cancelled" : "incomplete"},
                    {"reason", interrupted ? "interrupted" : phase + "_timeout"},
                    {"exit_code", interrupted ? 130 : 1},
                    {"original_reason", original_reason},
                    {"resource_release", "unconfirmed; process terminated without freeing live device resources"}});
            } catch (...) {}
            std::_Exit(rclcpp::ok() ? 1 : 130);
        }} {}
    ~Budget() {
        { std::lock_guard<std::mutex> lock{mutex_}; done_ = true; changed_.notify_all(); }
        if (worker_.joinable()) { worker_.join(); }
    }
private:
    std::mutex mutex_{};
    std::condition_variable changed_{};
    bool done_{};
    std::thread worker_{};
};

void writeLines(const std::filesystem::path &path, const std::vector<Json> &records) {
    std::ofstream output{path};
    output.exceptions(std::ios::failbit | std::ios::badbit);
    for (const auto &record : records) { output << record.dump() << '\n'; }
    output.flush(); output.close();
}
Json snapshot(const DroneTrackerNode &node) {
    Json result{Json::Object{}};
    for (const auto &name : node.list_parameters({}, 20).names) {
        const auto parameter{node.get_parameter(name)};
        Json value{};
        switch (parameter.get_type()) {
        case rclcpp::ParameterType::PARAMETER_BOOL: value = parameter.as_bool(); break;
        case rclcpp::ParameterType::PARAMETER_INTEGER: value = parameter.as_int(); break;
        case rclcpp::ParameterType::PARAMETER_DOUBLE: value = parameter.as_double(); break;
        case rclcpp::ParameterType::PARAMETER_STRING: value = parameter.as_string(); break;
        case rclcpp::ParameterType::PARAMETER_STRING_ARRAY:
            value = Json::Array{}; for (const auto &item : parameter.as_string_array()) { value.push(item); } break;
        case rclcpp::ParameterType::PARAMETER_INTEGER_ARRAY:
            value = Json::Array{}; for (const auto item : parameter.as_integer_array()) { value.push(item); } break;
        case rclcpp::ParameterType::PARAMETER_DOUBLE_ARRAY:
            value = Json::Array{}; for (const auto item : parameter.as_double_array()) { value.push(item); } break;
        case rclcpp::ParameterType::PARAMETER_BOOL_ARRAY:
            value = Json::Array{}; for (const auto item : parameter.as_bool_array()) { value.push(static_cast<bool>(item)); } break;
        case rclcpp::ParameterType::PARAMETER_BYTE_ARRAY:
            value = Json::Array{}; for (const auto item : parameter.as_byte_array()) { value.push(item); } break;
        default: break;
        }
        result[name] = Json{{"type", parameter.get_type_name()}, {"value", std::move(value)}};
    }
    return result;
}
bool complete(const Json &record) { return YAML::Load(record.dump())["complete"].as<bool>(); }
std::string readIdentityText(const std::filesystem::path &path) {
    std::ifstream input{path, std::ios::binary};
    if (!input) { return "unavailable"; }
    std::string value{std::istreambuf_iterator<char>{input}, {}};
    value.erase(std::remove(value.begin(), value.end(), '\0'), value.end());
    return value;
}
} // namespace

int run(const Config &config, const rclcpp::NodeOptions &options) {
    std::filesystem::create_directories(config.output.parent_path());
    if (!std::filesystem::create_directory(config.output)) { throw std::invalid_argument("Run directory already exists"); }
    std::filesystem::copy_file(config.configuration, config.output / "configuration.yaml");
    const auto begin{monotonicNs()};
    const auto deadline{checkedTime(static_cast<__int128>(begin)
        + static_cast<std::int64_t>(config.preparation_timeout_s * 1000000000))};
    std::atomic<int> child_pid{-1};
    auto cancelled{std::make_shared<std::atomic<bool>>(false)};
    rclcpp::on_shutdown([weak = std::weak_ptr<std::atomic<bool>>{cancelled}] {
        if (const auto flag{weak.lock()}) { flag->store(true); }
    }, options.context());
    std::unique_ptr<Budget> budget{std::make_unique<Budget>(config.output, "preparation",
        config.preparation_timeout_s, child_pid)};
    VideoCache cache{};
    MessageSource messages{};
    Clock clock{};
    Json manifest{{"schema_version", 1}, {"state", "preparing"}, {"source_revision", DRONE_OFFLINE_SOURCE_REVISION},
        {"program_sha256", recordingFileIdentity("/proc/self/exe")}, {"configuration_sha256",
            recordingFileIdentity(config.configuration.string())}, {"queue_capacity", config.queue_capacity},
        {"output_queue_bytes", config.output_queue_bytes}, {"diagnostics_mode", config.diagnostic_mode},
        {"labels_used_during_execution", false}, {"preparation_timeout_s", config.preparation_timeout_s},
        {"cleanup_timeout_s", config.cleanup_timeout_s}};
    struct utsname system{};
    ::uname(&system);
    manifest["platform"] = Json{{"machine", system.machine}, {"kernel", system.release}, {"host", system.nodename}};
    manifest["board_model"] = readIdentityText("/proc/device-tree/model");
    manifest["os_release"] = readIdentityText("/etc/os-release");
    manifest["ros_domain_id"] = std::getenv("ROS_DOMAIN_ID") ? std::getenv("ROS_DOMAIN_ID") : "default";
    Dl_info runtime{};
    if (::dladdr(::dlsym(RTLD_DEFAULT, "rknn_init"), &runtime) && runtime.dli_fname) {
        const auto library{std::filesystem::canonical(runtime.dli_fname)};
        manifest["runtime"] = Json{{"path", library.string()}, {"sha256", recordingFileIdentity(library.string())}};
    }
    manifest["inactive_settings"] = Json::Array{"camera capture", "physical display", "original-camera encoding",
        "Online need_save and bag sampling"};
    writeRecord(config.output / "run.json", manifest);
    Json models{Json::Object{}}, recorder_result{{"complete", false}}, diagnostic_result{{"complete", false}};
    std::shared_ptr<FrameQueue> queue{};
    std::unique_ptr<OutputRecorder> recorder{};
    std::unique_ptr<DiagnosticWorker> diagnostics{};
    std::unique_ptr<RosAdapters> adapters{};
    std::unique_ptr<Playback> playback{};
    std::shared_ptr<DroneTrackerNode> node{};
    rclcpp::executors::SingleThreadedExecutor executor{};
    std::mutex evidence_mutex{};
    std::map<std::string, std::int64_t> acknowledged{};
    std::string producer_failure{};
    std::vector<Json> initial_records{};
    std::uint64_t diagnostic_run_id{};
    int result{1}, diagnostic_status{-1};
    std::string reason{"preparation_failure"};
    bool released{};
    try {
        cache = prepareVideo(config.video, config.video_time_offset_ns, deadline, *cancelled);
        writeRecord(config.output / "preparation.json", cache.preparation);
        messages = prepareMessages(config, cache.ending_ns, deadline, cancelled.get());
        manifest["video"] = Json{{"path", config.video.string()}, {"sha256", cache.source_sha256},
            {"codec", cache.codec}, {"pixel_format", cache.pixel_format}, {"width", cache.width},
            {"height", cache.height}, {"frame_count", cache.frames.size()}, {"ending_ns", cache.ending_ns},
            {"time_base_num", cache.time_base_num}, {"time_base_den", cache.time_base_den}};
        manifest["input_files"] = messages.files;
        manifest["optional_missing_topics"] = messages.optional_missing;
        queue = std::make_shared<FrameQueue>(cache, config.queue_capacity);
        recorder = std::make_unique<OutputRecorder>(config.output, config.output_queue_bytes);
        const auto executable{std::filesystem::canonical("/proc/self/exe")};
        diagnostics = std::make_unique<DiagnosticWorker>(executable.parent_path() / "rk3576_diagnostic_worker",
            config.output / "diagnostics", deadline);
        child_pid = diagnostics->pid();
        auto observer{std::make_shared<Observer>()};
        observer->publication = [&](Publication publication) { recorder->offer(std::move(publication)); };
        observer->failure = [&](const std::string &failure) {
            std::lock_guard<std::mutex> lock{evidence_mutex};
            if (producer_failure.empty()) { producer_failure = failure; }
        };
        observer->input = [&](const std::string &topic, std::int64_t stamp) {
            std::lock_guard<std::mutex> lock{evidence_mutex}; acknowledged[topic] = stamp;
        };
        auto configured{options};
        auto overrides{configured.parameter_overrides()};
        overrides.emplace_back("diagnostics.mode", config.diagnostic_mode);
        overrides.emplace_back("diagnostics.socket", diagnostics->socket());
        configured.parameter_overrides(overrides);
        node = std::make_shared<DroneTrackerNode>(configured, std::make_unique<Factory>(queue, models),
            std::function<std::thread(std::function<void()>)>{}, std::function<void(const char *)>{}, nullptr, observer);
        if (!node->diagnosticsReady(static_cast<std::uint32_t>(diagnostics->pid()))) {
            throw std::runtime_error("Owned diagnostic protocol handshake failed");
        }
        diagnostic_run_id = node->diagnosticRunId();
        manifest["diagnostic_run_id"] = diagnostic_run_id;
        manifest["models"] = models;
        Json intrinsics{Json::Object{}};
        for (const auto &entry : node->intrinsicsMetadata()) { intrinsics[entry.first] = entry.second; }
        manifest["effective_intrinsics"] = std::move(intrinsics);
        writeRecord(config.output / "configuration.resolved.json", snapshot(*node));
        adapters = std::make_unique<RosAdapters>(messages, *node);
        executor.add_node(node); executor.add_node(adapters->node);
        while (!adapters->ready(config)) {
            if (!rclcpp::ok() || monotonicNs() >= deadline) { throw std::runtime_error("ROS input readiness timeout"); }
            executor.spin_once(std::chrono::milliseconds{5});
        }
        adapters->checkConflicts();
        clock.arm(config.source_origin_ns, 2000000000);
        std::int64_t previous_frame_ns{-1};
        for (const auto &frame : cache.frames) {
            previous_frame_ns = clock.frameTimeNs(frame.relative_ns, previous_frame_ns);
        }
        manifest["clock"] = Json{{"source_origin_ns", clock.source_ns}, {"epoch_origin_ns", clock.epoch_ns},
            {"monotonic_origin_ns", clock.monotonic_ns}, {"sample_uncertainty_ns", clock.sample_uncertainty_ns},
            {"video_time_offset_ns", config.video_time_offset_ns}, {"frame_quantization", "floor to microseconds"}};
        manifest["topics"] = adapters->topics();
        for (const auto &message : messages.initial) {
            adapters->publish(message, clock);
            initial_records.push_back(Json{{"schema_version", 1}, {"kind", "initial_snapshot"}, {"topic", message.topic},
                {"original_ns", message.original_ns}, {"rebased_ns", clock.rebase(message.original_ns)},
                {"bag_index", message.bag_index}, {"message_index", message.message_index},
                {"attempt_ns", monotonicNs()}, {"bag_time_ns", message.bag_time_ns}});
        }
        auto initialReady{[&] {
            std::lock_guard<std::mutex> lock{evidence_mutex};
            for (const auto &topic : config.required_topics) {
                if (topic == "/fpv/gimbal") {
                    const auto sample{std::find_if(messages.initial.begin(), messages.initial.end(),
                        [&](const auto &message) { return message.topic == topic; })};
                    if (sample == messages.initial.end() || acknowledged[topic] != clock.rebase(sample->original_ns) / 1000 * 1000) {
                        return false;
                    }
                }
            }
            return true;
        }};
        while (!initialReady()) {
            if (!rclcpp::ok() || monotonicNs() >= clock.monotonic_ns) {
                throw std::runtime_error("Required initial callback did not acknowledge before armed barrier");
            }
            executor.spin_once(std::chrono::milliseconds{2});
        }
        if (config.control_source == "automatic") {
            adapters->trigger("ON", clock.epoch_ns);
            while (!queue->active()) {
                if (!rclcpp::ok() || monotonicNs() >= clock.monotonic_ns) {
                    throw std::runtime_error("Automatic ON did not open the production source before armed barrier");
                }
                executor.spin_once(std::chrono::milliseconds{2});
            }
        }
        std::vector<Json> frames{};
        for (std::size_t index{}; index < cache.frames.size(); ++index) {
            const auto &frame{cache.frames[index]};
            const auto original{checkedTime(static_cast<__int128>(config.source_origin_ns) + frame.relative_ns)};
            frames.push_back(Json{{"schema_version", 1}, {"frame_id", index + 1}, {"frame_index", index},
                {"presentation_ticks", frame.ticks}, {"original_ns", original}, {"relative_ns", frame.relative_ns},
                {"rebased_ns", clock.rebase(original)}, {"width", cache.width}, {"height", cache.height},
                {"pixel_sha256", frame.sha256}});
        }
        writeLines(config.output / "frames.jsonl", frames);
        manifest["state"] = "running"; writeRecord(config.output / "run.json", manifest);
        if (monotonicNs() >= clock.monotonic_ns) { throw std::runtime_error("Preparation missed armed release barrier"); }
        playback = std::make_unique<Playback>(cache, messages, queue, *adapters, clock);
        budget.reset();
        playback->start(); released = true;
        std::int64_t graph_check{};
        while (!playback->done() && rclcpp::ok()) {
            executor.spin_once(std::chrono::milliseconds{2});
            {
                std::lock_guard<std::mutex> lock{evidence_mutex};
                if (!producer_failure.empty()) { throw std::runtime_error(producer_failure); }
            }
            if (recorder->failed()) { throw std::runtime_error("Mandatory output capture failed"); }
            if (!node->diagnosticsReady(static_cast<std::uint32_t>(diagnostics->pid())) || !diagnostics->alive()) {
                throw std::runtime_error("Current-run diagnostics lost or dropped evidence");
            }
            if (monotonicNs() - graph_check >= 100000000) {
                adapters->checkConflicts(); graph_check = monotonicNs();
                const auto offset{systemNs() - monotonicNs()};
                if (std::abs(offset - (clock.epoch_ns - clock.monotonic_ns)) > 5000000) {
                    throw std::runtime_error("System clock jump invalidated input mapping");
                }
            }
        }
        if (!rclcpp::ok()) { playback->stop(); }
        playback->join();
        if (!playback->error().empty()) { throw std::runtime_error(playback->error()); }
        result = rclcpp::ok() ? 0 : 130; reason = result == 0 ? "eof" : "interrupted";
    } catch (const std::exception &error) {
        reason = rclcpp::ok() ? std::string{released ? "runtime_failure: " : "preparation_failure: "} + error.what()
            : "interrupted";
        result = rclcpp::ok() ? 1 : 130;
        std::cerr << "Offline: " << reason << '\n';
    }
    budget.reset();
    writeRecord(config.output / "ending.json", Json{{"reason", reason}, {"exit_code", result}});
    budget = std::make_unique<Budget>(config.output, "cleanup", config.cleanup_timeout_s, child_pid);
    try {
        if (playback) { playback->stop(); playback->join(); }
        if (node) {
            // EOF has already been announced after the verified last interval. Let the production tail finish.
            if (result == 0 && queue) {
                const auto wait_end{monotonicNs() + static_cast<std::int64_t>(config.cleanup_timeout_s * 500000000)};
                while (queue->active() && monotonicNs() < wait_end && rclcpp::ok()) {
                    executor.spin_once(std::chrono::milliseconds{2});
                }
            }
            if (adapters && rclcpp::ok()) {
                adapters->trigger("OFF", systemNs());
                executor.spin_some();
            }
            node->shutdown(); executor.remove_node(node);
            if (adapters) { executor.remove_node(adapters->node); }
            node.reset();
        }
        if (playback) {
            std::vector<Json> records{};
            records.insert(records.end(), initial_records.begin(), initial_records.end());
            records.insert(records.end(), playback->records().begin(), playback->records().end());
            writeLines(config.output / "replay.jsonl", records);
        } else { writeLines(config.output / "replay.jsonl", initial_records); }
        if (queue) { writeRecord(config.output / "frame-dispositions.json", queue->records()); }
        if (recorder) { recorder_result = recorder->finish(); }
        if (diagnostics) {
            diagnostic_status = diagnostics->stop(monotonicNs() + 2000000000); child_pid = -1;
            diagnostic_result = exportDiagnostics(config.output / "diagnostics", diagnostic_run_id);
        }
        if (result == 0 && (!complete(recorder_result) || !complete(diagnostic_result)
            || diagnostic_status != 0 || !producer_failure.empty())) {
            result = 1; reason = "incomplete_output_or_diagnostic_evidence";
        }
        if (!std::filesystem::exists(config.output / "preparation.json")) {
            writeRecord(config.output / "preparation.json", Json{{"schema_version", 1}, {"complete", false},
                {"reason", reason}, {"begin_ns", begin}, {"end_ns", monotonicNs()}});
        }
        manifest["state"] = "final"; manifest["models"] = models;
        writeRecord(config.output / "run.json", manifest);
        Json hashes{Json::Object{}};
        for (const auto &file : std::filesystem::recursive_directory_iterator(config.output)) {
            if (file.is_regular_file() && file.path().filename() != "completion.json"
                && file.path().extension() != ".partial") {
                hashes[std::filesystem::relative(file.path(), config.output).string()] = recordingFileIdentity(file.path().string());
            }
        }
        writeRecord(config.output / "completion.json", Json{{"schema_version", 1}, {"complete", result == 0},
            {"state", result == 0 ? "complete" : result == 130 ? "cancelled" : "incomplete"}, {"reason", reason},
            {"exit_code", result}, {"diagnostic_wait_status", diagnostic_status}, {"outputs", recorder_result},
            {"producer_failure", producer_failure},
            {"diagnostics", diagnostic_result}, {"file_sha256", std::move(hashes)}});
    } catch (const std::exception &error) {
        std::cerr << "Offline finalization failed: " << error.what() << '\n'; result = result == 130 ? 130 : 1;
    }
    budget.reset();
    return result;
}
} // namespace offline
