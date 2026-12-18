#ifndef DRONE_TRACKER_TARGET_OBSERVATION_H
#define DRONE_TRACKER_TARGET_OBSERVATION_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include <opencv2/core/types.hpp>
#include <vision_msgs/msg/detection2_d.hpp>

// Build one capture-time Detection2D and preserve the one-shot re-anchor marker.
class TargetObservationBuilder
{
public:
    void reset()
    {
        last_stamp_ns_ = 0;
        pending_reanchor_ = false;
    }

    int64_t lastStamp() const { return last_stamp_ns_; }

    /** @brief Choose the exact node time or a full microsecond beyond the last box. */
    int64_t offStamp(int64_t now_ns) const {
        return std::max(now_ns, last_stamp_ns_ + 1000);
    }

    bool build(const cv::Rect2d* box, int64_t stamp_ns, bool reanchored,
               vision_msgs::msg::Detection2D& detection)
    {
        const bool valid_box{box && std::isfinite(box->x) && std::isfinite(box->y)
            && std::isfinite(box->width) && std::isfinite(box->height) && box->width > 0 && box->height > 0};
        if (reanchored) { pending_reanchor_ = true; }
        if (stamp_ns <= last_stamp_ns_) { return false; }
        last_stamp_ns_ = stamp_ns;
        detection = vision_msgs::msg::Detection2D();
        detection.header.stamp.sec = static_cast<int32_t>(stamp_ns / 1000000000);
        detection.header.stamp.nanosec = static_cast<uint32_t>(stamp_ns % 1000000000);
        if (!valid_box) { return true; }

        detection.id = pending_reanchor_ ? "reanchored" : "";
        pending_reanchor_ = false;
        detection.header.frame_id = "camera_frame";
        const cv::Point2d center(box->x + box->width / 2.0, box->y + box->height / 2.0);
        detection.bbox.center.position.x = center.x;
        detection.bbox.center.position.y = center.y;
        detection.bbox.size_x = box->width;
        detection.bbox.size_y = box->height;
        return true;
    }

private:
    int64_t last_stamp_ns_ = 0;
    bool pending_reanchor_ = false;
};

#endif // DRONE_TRACKER_TARGET_OBSERVATION_H
