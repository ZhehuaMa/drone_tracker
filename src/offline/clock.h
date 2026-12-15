#ifndef DRONE_OFFLINE_CLOCK_H
#define DRONE_OFFLINE_CLOCK_H

#include <chrono>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace offline {
/** @brief Checked integer clock arithmetic; no floating-point absolute timestamps. */
inline std::int64_t checkedTime(__int128 value) {
    if (value < std::numeric_limits<std::int64_t>::min() || value > std::numeric_limits<std::int64_t>::max()) {
        throw std::overflow_error("Offline timestamp overflow");
    }
    return static_cast<std::int64_t>(value);
}
inline std::int64_t presentationNs(std::int64_t ticks, int numerator, int denominator) {
    if (numerator <= 0 || denominator <= 0) { throw std::invalid_argument("Invalid video time base"); }
    return checkedTime(static_cast<__int128>(ticks) * numerator * 1000000000 / denominator);
}
/** @brief Reject source times that cannot remain unique in the production microsecond frame interface. */
inline void validateFrameTime(std::int64_t current_ns, std::int64_t previous_ns = -1) {
    if (current_ns < 0 || (previous_ns >= 0
        && (current_ns <= previous_ns || current_ns / 1000 <= previous_ns / 1000))) {
        throw std::runtime_error("Video times repeat, decrease, or collide in microseconds");
    }
}
inline std::int64_t monotonicNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline std::int64_t systemNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
struct Clock {
    std::int64_t source_ns{}, epoch_ns{}, monotonic_ns{}, sample_uncertainty_ns{};
    void arm(std::int64_t source, std::int64_t lead_ns = 1000000000) {
        source_ns = source;
        const auto before{monotonicNs()};
        epoch_ns = systemNs();
        const auto after{monotonicNs()};
        sample_uncertainty_ns = after - before;
        monotonic_ns = checkedTime(static_cast<__int128>(before) + (after - before) / 2 + lead_ns);
        epoch_ns = checkedTime(static_cast<__int128>(epoch_ns) + lead_ns);
    }
    std::int64_t rebase(std::int64_t original) const {
        return checkedTime(static_cast<__int128>(epoch_ns) + original - source_ns);
    }
    std::int64_t scheduled(std::int64_t relative) const {
        return checkedTime(static_cast<__int128>(monotonic_ns) + relative);
    }
    /** @brief Check the timestamp after rebasing, before the production microsecond conversion. */
    std::int64_t frameTimeNs(std::int64_t relative, std::int64_t previous_ns = -1) const {
        const auto stamp{checkedTime(static_cast<__int128>(epoch_ns) + relative)};
        validateFrameTime(stamp, previous_ns);
        return stamp;
    }
};
} // namespace offline
#endif // DRONE_OFFLINE_CLOCK_H
