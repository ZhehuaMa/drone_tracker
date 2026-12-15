#include "output_recorder.h"

#include <fstream>
#include <set>
#include <stdexcept>
#include <rosbag2_cpp/reader.hpp>
#include <rosbag2_cpp/writer.hpp>
#include <openssl/evp.h>

namespace offline {
OutputRecorder::OutputRecorder(std::filesystem::path directory, std::size_t maximum_bytes,
                               std::function<void(const char *)> io_hook)
    : directory_{std::move(directory)}, maximum_bytes_{maximum_bytes}, io_hook_{std::move(io_hook)} {
    std::promise<void> ready{};
    auto future{ready.get_future()};
    worker_ = std::thread{[this, ready = std::move(ready)]() mutable { write(std::move(ready)); }};
    future.get();
    if (failed()) { finish(); throw std::runtime_error("Output recorder could not open"); }
}
OutputRecorder::~OutputRecorder() noexcept { try { finish(); } catch (...) {} }
void OutputRecorder::offer(Publication publication) {
    const auto bytes{publication.payload->size()};
    std::lock_guard<std::mutex> lock{mutex_};
    auto &counts{counts_[publication.topic]};
    ++counts.offered;
    const auto &event{publication.identity};
    Json record{{"schema_version", 1}, {"attempt_id", index_.size() + 1}, {"topic", publication.topic},
        {"type", publication.type}, {"start_ns", publication.start_ns}, {"end_ns", publication.end_ns},
        {"success", publication.success}, {"control", publication.control},
        {"run_id", event.run_id}, {"round_id", event.round_id}, {"update_id", event.update_id},
        {"request_id", event.request_id}, {"capture_id", event.frame.capture_id},
        {"frame_time_us", event.frame_time_us}, {"observation_id", event.values[0]},
        {"reference_ns", publication.stamp_ns}, {"payload_bytes", bytes}, {"written", false}};
    if (publication.has_observation) {
        Json values{Json::Array{}};
        for (double value : publication.observation) { values.push(value); }
        record["observation"] = std::move(values); record["valid"] = publication.valid;
    }
    const auto index{index_.size()};
    const bool accepted{!sealed_ && error_.empty() && bytes <= maximum_bytes_ - bytes_};
    record["accepted"] = accepted;
    index_.push_back(std::move(record));
    if (!accepted) {
        if (error_.empty()) { error_ = sealed_ ? "Publication after output seal" : "Output queue overflow"; }
        return;
    }
    ++counts.accepted; bytes_ += bytes;
    queue_.push_back({index, bytes, std::move(publication)});
    changed_.notify_one();
}
void OutputRecorder::fail(const std::string &reason) {
    std::lock_guard<std::mutex> lock{mutex_}; if (error_.empty()) { error_ = reason; } changed_.notify_all();
}
bool OutputRecorder::failed() const { std::lock_guard<std::mutex> lock{mutex_}; return !error_.empty(); }

void OutputRecorder::write(std::promise<void> ready) noexcept {
    bool announced{};
    try {
        rosbag2_cpp::Writer writer{};
        if (io_hook_) { io_hook_("open"); }
        rosbag2_storage::StorageOptions storage{};
        storage.uri = (directory_ / "outputs").string(); storage.storage_id = "sqlite3";
        writer.open(storage);
        ready.set_value(); announced = true;
        std::set<std::string> topics{};
        std::uint64_t bag_index{};
        while (true) {
            Work work{};
            {
                std::unique_lock<std::mutex> lock{mutex_};
                changed_.wait(lock, [this] { return sealed_ || !queue_.empty(); });
                if (queue_.empty()) { if (sealed_) { break; } continue; }
                work = std::move(queue_.front()); queue_.pop_front();
            }
            auto &publication{work.publication};
            if (topics.insert(publication.topic).second) {
                writer.create_topic({publication.topic, publication.type, "cdr", ""});
            }
            std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
            unsigned digest_size{};
            const auto &bytes{publication.payload->get_rcl_serialized_message()};
            if (EVP_Digest(bytes.buffer, bytes.buffer_length, digest.data(), &digest_size,
                EVP_sha256(), nullptr) != 1) { throw std::runtime_error("Output payload hashing failed"); }
            std::ostringstream hash{}; hash << std::hex << std::setfill('0');
            for (unsigned index{}; index < digest_size; ++index) { hash << std::setw(2) << unsigned{digest[index]}; }
            if (io_hook_) { io_hook_("write"); }
            writer.write(publication.payload, publication.topic, publication.type,
                rclcpp::Time{static_cast<std::int64_t>(publication.end_ns)});
            {
                std::lock_guard<std::mutex> lock{mutex_};
                ++counts_[publication.topic].written;
                index_[work.record]["written"] = true;
                index_[work.record]["payload_sha256"] = hash.str();
                index_[work.record]["bag_message_index"] = ++bag_index;
                bytes_ -= work.bytes;
            }
        }
        if (io_hook_) { io_hook_("flush"); io_hook_("close"); }
        writer.close();
        rosbag2_cpp::Reader reader{};
        reader.open(storage.uri);
        while (reader.has_next()) { ++readback_[reader.read_next()->topic_name]; }
        reader.close();
    } catch (const std::exception &error) { fail(error.what()); }
    catch (...) { fail("Unknown output writer failure"); }
    if (!announced) { try { ready.set_value(); } catch (...) {} }
}
Json OutputRecorder::finish() {
    {
        std::lock_guard<std::mutex> lock{mutex_}; sealed_ = true; changed_.notify_all();
    }
    if (worker_.joinable()) { worker_.join(); }
    std::lock_guard<std::mutex> lock{mutex_};
    if (!finished_) {
        std::ofstream output{directory_ / "publications.jsonl"};
        output.exceptions(std::ios::failbit | std::ios::badbit);
        for (const auto &record : index_) { output << record.dump() << '\n'; }
        output.flush(); output.close(); finished_ = true;
    }
    Json topics{Json::Object{}};
    bool complete{error_.empty()};
    for (const auto &entry : counts_) {
        const auto &count{entry.second};
        const auto readback{readback_[entry.first]};
        if (count.offered != count.accepted || count.accepted != count.written || count.written != readback) {
            complete = false;
        }
        topics[entry.first] = Json{{"offered", count.offered}, {"accepted", count.accepted},
            {"written", count.written}, {"unwritten", count.offered - count.written}, {"readback", readback}};
    }
    return Json{{"complete", complete}, {"error", error_}, {"topics", std::move(topics)}};
}
} // namespace offline
