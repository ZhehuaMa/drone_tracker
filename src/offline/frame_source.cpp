#include "frame_source.h"

#include "diagnostics/recorder.h"
#include "platform/rk3576/host_frame.h"

namespace offline {
FrameQueue::FrameQueue(const VideoCache &prepared, std::size_t capacity)
    : cache{prepared}, dispositions_(prepared.frames.size(), "unsupplied"), rounds_(prepared.frames.size(), 0),
      capacity_{capacity} {
    status_.state = FrameSourceState::Ready;
    status_.path = "offline-cache";
    status_.time_source = "rebased-original-presentation";
}
void FrameQueue::open() {
    std::lock_guard<std::mutex> lock{mutex_};
    if (active_) { return; }
    active_ = true; ++round_;
    status_.state = eof_ ? FrameSourceState::Eof : FrameSourceState::Running;
    wake_.notify_all();
}
void FrameQueue::close() {
    std::lock_guard<std::mutex> lock{mutex_};
    active_ = false;
    for (const auto &item : queue_) { dispositions_[item.first] = "round_stop_residual"; }
    queue_.clear();
    status_.state = eof_ ? FrameSourceState::Eof : FrameSourceState::Stopped;
    wake_.notify_all();
}
void FrameQueue::eof() {
    std::lock_guard<std::mutex> lock{mutex_};
    eof_ = true; status_.state = FrameSourceState::Eof; wake_.notify_all();
}
bool FrameQueue::supply(std::size_t index, std::uint64_t stamp_us) {
    std::lock_guard<std::mutex> lock{mutex_};
    ++status_.read; status_.frame_index = index;
    if (!active_) { dispositions_[index] = "inactive"; return false; }
    rounds_[index] = round_;
    if (queue_.size() >= capacity_) { dispositions_[index] = "queue_rejected"; ++status_.dropped; return false; }
    diagnostics::FrameIdentity identity{index + 1, round_, 0, diagnostics::CaptureKnown};
    auto frame{rk3576::retainGrayFrame(cache.frames[index].gray, stamp_us, identity)};
    queue_.emplace_back(index, std::move(frame));
    dispositions_[index] = "enqueued"; ++status_.enqueued;
    wake_.notify_one();
    return true;
}
bool FrameQueue::take(FrameRef &frame, std::chrono::microseconds timeout) {
    std::unique_lock<std::mutex> lock{mutex_};
    if (timeout.count() > 0) { wake_.wait_for(lock, timeout, [&] { return !queue_.empty() || !active_ || eof_; }); }
    if (queue_.empty() || !active_) { return false; }
    const auto index{queue_.front().first};
    frame = std::move(queue_.front().second); queue_.pop_front();
    dispositions_[index] = "dequeued";
    return true;
}
FrameSourceStatus FrameQueue::status() const { std::lock_guard<std::mutex> lock{mutex_}; return status_; }
bool FrameQueue::active() const { std::lock_guard<std::mutex> lock{mutex_}; return active_; }
void FrameQueue::selected(std::size_t index) {
    std::lock_guard<std::mutex> lock{mutex_}; dispositions_.at(index) = "selected";
}
Json FrameQueue::records() const {
    std::lock_guard<std::mutex> lock{mutex_};
    Json result{Json::Array{}};
    for (std::size_t index{}; index < dispositions_.size(); ++index) {
        const auto disposition{dispositions_[index] == "enqueued" ? "termination_residual" : dispositions_[index]};
        result.push(Json{{"frame_id", index + 1}, {"round_id", rounds_[index]}, {"disposition", disposition}});
    }
    return result;
}
} // namespace offline
