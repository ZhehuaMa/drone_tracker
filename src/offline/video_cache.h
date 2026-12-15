#ifndef DRONE_OFFLINE_VIDEO_CACHE_H
#define DRONE_OFFLINE_VIDEO_CACHE_H

#include <atomic>
#include <filesystem>
#include <functional>
#include <vector>
#include <opencv2/core.hpp>

#include "records.h"

namespace offline {
struct CachedFrame {
    cv::Mat gray{};
    std::int64_t ticks{}, relative_ns{}, duration_ns{};
    std::string sha256{};
};
/** @brief Complete immutable decoded luminance cache, owned by the controller. */
struct VideoCache {
    std::vector<CachedFrame> frames{};
    std::string source_sha256{}, codec{}, pixel_format{};
    std::uint64_t bytes{};
    std::int64_t ending_ns{};
    int time_base_num{}, time_base_den{}, width{}, height{};
    Json preparation{};
};
VideoCache prepareVideo(const std::filesystem::path &path, std::int64_t offset_ns,
                        std::int64_t deadline_ns, const std::atomic<bool> &cancelled,
                        const std::function<cv::Mat(int, int)> &allocator = {});
} // namespace offline
#endif // DRONE_OFFLINE_VIDEO_CACHE_H
