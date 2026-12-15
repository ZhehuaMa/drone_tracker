#include "playback.h"

#include <limits>

namespace offline {
Playback::Playback(const VideoCache &cache, const MessageSource &messages, std::shared_ptr<FrameQueue> queue,
                   RosAdapters &adapters, Clock clock)
    : cache_{cache}, messages_{messages}, queue_{std::move(queue)}, adapters_{adapters}, clock_{clock} {
    records_.reserve(cache.frames.size() + messages.messages.size());
}
Playback::~Playback() { stop(); join(); }
void Playback::start() {
    if (worker_.joinable() || done_) { throw std::logic_error("Playback can be released only once"); }
    worker_ = std::thread{[this] { supply(); }};
}
void Playback::stop() { stopping_ = true; wake_.notify_all(); }
void Playback::join() { if (worker_.joinable()) { worker_.join(); } }
bool Playback::wait(std::int64_t deadline) {
    std::unique_lock<std::mutex> lock{mutex_};
    wake_.wait_until(lock, std::chrono::steady_clock::time_point{std::chrono::nanoseconds{deadline}},
        [this] { return stopping_.load(); });
    return !stopping_;
}
void Playback::supply() noexcept {
    try {
        std::size_t frame{}, message{};
        while (frame < cache_.frames.size() || message < messages_.messages.size()) {
            const auto frame_time{frame < cache_.frames.size() ? cache_.frames[frame].relative_ns : INT64_MAX};
            const auto message_time{message < messages_.messages.size()
                ? messages_.messages[message].relative_ns : INT64_MAX};
            const auto relative{std::min(frame_time, message_time)};
            const auto planned{clock_.scheduled(relative)};
            if (!wait(planned)) { break; }
            const auto begin{monotonicNs()};
            if (message_time <= frame_time) {
                const auto &input{messages_.messages[message++]};
                adapters_.publish(input, clock_);
                records_.push_back(Json{{"schema_version", 1}, {"kind", "message"}, {"topic", input.topic},
                    {"bag_index", input.bag_index}, {"message_index", input.message_index},
                    {"original_ns", input.original_ns}, {"bag_time_ns", input.bag_time_ns},
                    {"rebased_ns", clock_.rebase(input.original_ns)}, {"planned_ns", planned},
                    {"attempt_ns", begin}, {"completion_ns", monotonicNs()}, {"delivery", "attempted"}});
            } else {
                const auto stamp{clock_.frameTimeNs(relative)};
                const bool enqueued{queue_->supply(frame, static_cast<std::uint64_t>(stamp / 1000))};
                records_.push_back(Json{{"schema_version", 1}, {"kind", "frame"}, {"frame_id", frame + 1},
                    {"planned_ns", planned}, {"attempt_ns", begin}, {"completion_ns", monotonicNs()},
                    {"enqueued", enqueued}, {"lateness_ns", begin - planned}});
                ++frame;
            }
        }
        if (!stopping_) { wait(clock_.scheduled(cache_.ending_ns)); }
        queue_->eof();
    } catch (const std::exception &error) { error_ = error.what(); queue_->eof(); }
    catch (...) { error_ = "Unknown playback failure"; queue_->eof(); }
    done_ = true;
}
} // namespace offline
