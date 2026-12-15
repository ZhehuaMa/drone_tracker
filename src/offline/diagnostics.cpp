#include "diagnostics.h"

#include <algorithm>
#include <csignal>
#include <fstream>
#include <set>
#include <spawn.h>
#include <stdexcept>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <rclcpp/rclcpp.hpp>

#include "clock.h"
#include "diagnostics/storage.h"

extern char **environ;

namespace offline {
DiagnosticWorker::DiagnosticWorker(std::filesystem::path executable, std::filesystem::path output,
                                   std::int64_t deadline_ns) {
    socket_ = "/tmp/drone-offline-" + std::to_string(::getpid()) + "-" + std::to_string(monotonicNs()) + ".sock";
    std::vector<std::string> arguments{executable.string(), "--socket", socket_, "--directory", output.string(),
        "--minimum-free-bytes", "0", "--total-bytes", "4294967296", "--owner-pid", std::to_string(::getpid())};
    std::vector<char *> argv{};
    for (auto &argument : arguments) { argv.push_back(argument.data()); }
    argv.push_back(nullptr);
    const int error{::posix_spawn(&pid_, executable.c_str(), nullptr, nullptr, argv.data(), environ)};
    if (error != 0) { pid_ = -1; throw std::runtime_error("Cannot start owned diagnostic worker: " + std::to_string(error)); }
    while (!std::filesystem::exists(socket_)) {
        if (!alive() || monotonicNs() >= deadline_ns || !rclcpp::ok()) {
            stop(monotonicNs() + 1000000000);
            std::error_code ignored{};
            std::filesystem::remove(socket_, ignored); std::filesystem::remove(socket_ + ".lock", ignored);
            throw std::runtime_error("Diagnostic worker startup failed or timed out");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
}
DiagnosticWorker::~DiagnosticWorker() noexcept {
    try { stop(monotonicNs() + 1000000000); } catch (...) {}
    std::error_code ignored{};
    std::filesystem::remove(socket_, ignored);
    std::filesystem::remove(socket_ + ".lock", ignored);
}
bool DiagnosticWorker::alive() const { return pid_ > 0 && ::kill(pid_, 0) == 0; }
int DiagnosticWorker::stop(std::int64_t deadline_ns) {
    if (pid_ <= 0) { return status_; }
    ::kill(pid_, SIGTERM);
    while (true) {
        const auto result{::waitpid(pid_, &status_, WNOHANG)};
        if (result == pid_) { pid_ = -1; break; }
        if (result < 0) { pid_ = -1; status_ = -1; break; }
        if (monotonicNs() >= deadline_ns) {
            ::kill(pid_, SIGKILL); ::waitpid(pid_, &status_, 0); pid_ = -1; break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    return status_;
}
Json exportDiagnostics(const std::filesystem::path &directory, std::uint64_t run_id) {
    std::filesystem::create_directories(directory);
    std::vector<std::filesystem::path> files{};
    for (const auto &entry : std::filesystem::recursive_directory_iterator(directory)) {
        if (entry.is_regular_file() && entry.path().extension() == ".dtd") { files.push_back(entry.path()); }
    }
    std::sort(files.begin(), files.end());
    bool complete{!files.empty()};
    Json inventory{Json::Array{}};
    std::vector<diagnostics::Event> events{};
    std::set<std::tuple<std::uint64_t, std::uint32_t, std::uint64_t>> identities{};
    for (const auto &file : files) {
        const auto scan{diagnostics::scan(file)};
        bool dropped{};
        for (const auto &commit : scan.commits) {
            for (const auto count : commit.dropped) { dropped = dropped || count != 0; }
        }
        complete = complete && scan.complete && !scan.damaged && !scan.unknown_version
            && !scan.commits.empty() && !dropped;
        inventory.push(Json{{"path", std::filesystem::relative(file, directory).string()},
            {"complete", scan.complete}, {"damaged", scan.damaged}, {"commits", scan.commits.size()},
            {"dropped", dropped}, {"valid_bytes", scan.valid_bytes}});
        for (const auto &event : scan.events) {
            if (event.run_id != run_id || event.type == diagnostics::Type::Gap
                || event.type == diagnostics::Type::AbnormalEnd) { complete = false; }
            if (event.producer_seq && !identities.emplace(event.run_id, event.producer_id, event.producer_seq).second) {
                complete = false;
            }
            events.push_back(event);
        }
    }
    std::stable_sort(events.begin(), events.end(), [](const auto &left, const auto &right) {
        return std::tie(left.mono_ns, left.producer_id, left.producer_seq)
            < std::tie(right.mono_ns, right.producer_id, right.producer_seq);
    });
    std::ofstream output{directory / "events.jsonl"};
    output.exceptions(std::ios::failbit | std::ios::badbit);
    for (const auto &event : events) {
        Json values{Json::Array{}}, counts{Json::Array{}}, box{Json::Array{}}, other{Json::Array{}};
        for (const auto value : event.values) { values.push(value); }
        for (const auto value : event.counts) { counts.push(value); }
        for (const auto value : event.box) { box.push(static_cast<double>(value)); }
        for (const auto value : event.other_box) { other.push(static_cast<double>(value)); }
        Json record{{"version", event.format_version}, {"type", static_cast<unsigned>(event.type)},
            {"reason", static_cast<unsigned>(event.reason)}, {"flags", event.flags}, {"run_id", event.run_id},
            {"round_id", event.round_id}, {"producer_id", event.producer_id}, {"producer_seq", event.producer_seq},
            {"mono_ns", event.mono_ns}, {"capture_id", event.frame.capture_id}, {"frame_flags", event.frame.flags},
            {"driver_sequence", event.frame.driver_sequence}, {"update_id", event.update_id},
            {"tracker_frame_id", event.tracker_frame_id}, {"request_id", event.request_id},
            {"source_update_id", event.source_update_id}, {"source_tracker_frame_id", event.source_tracker_frame_id},
            {"frame_time_us", event.frame_time_us}, {"prediction_us", event.prediction_us},
            {"duration_ns", event.duration_ns}, {"values", std::move(values)}, {"counts", std::move(counts)},
            {"box", std::move(box)}, {"other_box", std::move(other)}, {"score", static_cast<double>(event.score)},
            {"iou", static_cast<double>(event.iou)}, {"threshold", static_cast<double>(event.threshold)},
            {"highest_score", static_cast<double>(event.highest_score)}};
        output << record.dump() << '\n';
    }
    output.flush(); output.close();
    return Json{{"complete", complete}, {"run_id", run_id}, {"files", std::move(inventory)}, {"events", events.size()}};
}
} // namespace offline
