#ifndef DRONE_OFFLINE_PLAYBACK_H
#define DRONE_OFFLINE_PLAYBACK_H

#include <atomic>
#include <thread>

#include "frame_source.h"
#include "ros_adapters.h"

namespace offline {
/** @brief Independently scheduled original-speed supply with a wakeable stop. */
class Playback {
public:
    Playback(const VideoCache &cache, const MessageSource &messages, std::shared_ptr<FrameQueue> queue,
             RosAdapters &adapters, Clock clock);
    ~Playback();
    void start();
    void stop();
    void join();
    bool done() const noexcept { return done_.load(); }
    const std::vector<Json> &records() const { return records_; }
    const std::string &error() const { return error_; }
private:
    void supply() noexcept;
    bool wait(std::int64_t deadline);
    const VideoCache &cache_;
    const MessageSource &messages_;
    std::shared_ptr<FrameQueue> queue_{};
    RosAdapters &adapters_;
    Clock clock_{};
    std::thread worker_{};
    std::mutex mutex_{};
    std::condition_variable wake_{};
    std::atomic<bool> stopping_{false}, done_{false};
    std::vector<Json> records_{};
    std::string error_{};
};
} // namespace offline
#endif // DRONE_OFFLINE_PLAYBACK_H
