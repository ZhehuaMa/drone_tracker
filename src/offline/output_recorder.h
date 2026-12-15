#ifndef DRONE_OFFLINE_OUTPUT_RECORDER_H
#define DRONE_OFFLINE_OUTPUT_RECORDER_H

#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <thread>

#include "observer.h"
#include "records.h"

namespace offline {
/** @brief Bounded asynchronous source capture; accepted byte accounting includes in-flight work. */
class OutputRecorder {
public:
    OutputRecorder(std::filesystem::path directory, std::size_t maximum_bytes,
                   std::function<void(const char *)> io_hook = {});
    ~OutputRecorder() noexcept;
    void offer(Publication publication);
    void fail(const std::string &reason);
    bool failed() const;
    Json finish();
private:
    struct Work { std::size_t record{}, bytes{}; Publication publication{}; };
    struct Counts { std::uint64_t offered{}, accepted{}, written{}; };
    void write(std::promise<void> ready) noexcept;
    std::filesystem::path directory_{};
    mutable std::mutex mutex_{};
    std::condition_variable changed_{};
    std::deque<Work> queue_{};
    std::vector<Json> index_{};
    std::map<std::string, Counts> counts_{};
    std::thread worker_{};
    std::size_t bytes_{}, maximum_bytes_{};
    bool sealed_{}, finished_{};
    std::string error_{};
    std::map<std::string, std::uint64_t> readback_{};
    std::function<void(const char *)> io_hook_{};
};
} // namespace offline
#endif // DRONE_OFFLINE_OUTPUT_RECORDER_H
