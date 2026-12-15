#ifndef DRONE_OFFLINE_FRAME_SOURCE_H
#define DRONE_OFFLINE_FRAME_SOURCE_H

#include <condition_variable>
#include <deque>
#include <mutex>

#include "platform/platform_factory.h"
#include "video_cache.h"

namespace offline {
/** @brief Shared source state: one scheduler producer, one production consumer, round-local admission. */
class FrameQueue {
public:
    explicit FrameQueue(const VideoCache &cache, std::size_t capacity);
    void open();
    void close();
    void eof();
    bool supply(std::size_t index, std::uint64_t stamp_us);
    bool take(FrameRef &frame, std::chrono::microseconds timeout);
    FrameSourceStatus status() const;
    bool active() const;
    void selected(std::size_t index);
    Json records() const;
    const VideoCache &cache;
private:
    mutable std::mutex mutex_{};
    std::condition_variable wake_{};
    std::deque<std::pair<std::size_t, FrameRef>> queue_{};
    std::vector<std::string> dispositions_{};
    std::vector<std::uint64_t> rounds_{};
    FrameSourceStatus status_{};
    std::size_t capacity_{};
    bool active_{}, eof_{};
    std::uint64_t round_{};
};

/** @brief A round gate owns no supplier and cannot rewind the clip. */
class FrameSource final : public ::FrameSource {
public:
    explicit FrameSource(std::shared_ptr<FrameQueue> queue) : queue_{std::move(queue)} {}
    ~FrameSource() override { stop(); }
    bool start() override { queue_->open(); return true; }
    bool stop() override { queue_->close(); return true; }
    bool isRunning() const override { return queue_->active(); }
    FrameSourceStatus status() const override { return queue_->status(); }
    bool getImageSize(int &width, int &height) const override {
        width = queue_->cache.width; height = queue_->cache.height; return width > 0 && height > 0;
    }
    bool waitFrame(FrameRef &frame, std::chrono::microseconds timeout) override { return queue_->take(frame, timeout); }
    bool tryFrame(FrameRef &frame) override { return queue_->take(frame, std::chrono::microseconds{0}); }
    void configureRecording(bool, const std::string &, const std::string &) override {}
private:
    std::shared_ptr<FrameQueue> queue_{};
};
} // namespace offline
#endif // DRONE_OFFLINE_FRAME_SOURCE_H
