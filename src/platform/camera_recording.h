#ifndef PLATFORM_CAMERA_RECORDING_H
#define PLATFORM_CAMERA_RECORDING_H

#include <cstdint>
#include <string>
#include <vector>
#include "frame/recording_receipt.h"

/** @brief 独立相机录像启动配置；单位为字节、秒及毫秒，不含平台 SDK 类型。 */
struct CameraRecordingConfig {
    static constexpr std::int64_t DEFAULT_BITRATE_BPS{90000000};

    bool enabled{false};
    std::string directory{"/var/lib/drone_tracker/recordings"};
    std::string codec{"mjpeg"};
    std::int64_t jpeg_quality{90};
    bool isMjpeg() const { return codec == "mjpeg"; }
    bool validCodecSettings() const {
        return (isMjpeg() || codec == "h264") && jpeg_quality >= 1 && jpeg_quality <= 100;
    }
    std::int64_t bitrate_bps{DEFAULT_BITRATE_BPS};
    int segment_seconds{60};
    int sync_interval_ms{1000};
    std::uint64_t max_total_bytes{21474836480ULL};
    std::uint64_t min_free_bytes{5368709120ULL};
    /** @brief 初始化时取得的程序/模型身份及完整参数文本；不在采集路径读取文件。 */
    std::string identity{};
    /** @brief 身份等录像专属准备失败；本轮报告失败，不阻止健康的跟踪启动。 */
    std::string preparation_error{};
    std::uint64_t stream_id{}, tracking_round{}, request_generation{};
};

/** @brief 与跟踪状态独立的录像快照；同步未知时不得把落后量当作零。 */
struct CameraRecordingStatus {
    RecordingRequest request{};
    bool terminal{};
    bool enabled{};
    std::string phase{"disabled"};
    std::string reason{};
    std::string session{};
    std::uint64_t round{}, stream_id{}, tracking_round{};
    std::uint64_t attempted{};
    std::uint64_t accepted{};
    std::uint64_t dropped{};
    std::uint64_t cancelled{};
    std::uint64_t encoded{};
    std::uint64_t written{};
    std::uint64_t synced{};
    std::uint64_t total_bytes{};
    std::uint64_t free_bytes{};
    bool synced_known{};
    std::int64_t latest_frame_us{};
    std::int64_t last_synced_frame_us{};
    std::int64_t last_sync_monotonic_us{};
    std::int64_t sync_duration_us{};
    std::int64_t prepare_us{};
    std::int64_t stop_us{};
};

/**
 * @brief Optional camera recording commands, independent of capture start/stop.
 * Commands only change desired session state. Resource preparation and close run on
 * the camera's control executor. OFF closes reception before returning.
 */
enum class RecordingEndReason { UserOff, TrackingFailure, CameraFailure, ServiceExit };
class CameraRecordingControl {
public:
    virtual ~CameraRecordingControl() = default;
    /** @brief Current request snapshot cannot inherit readiness from a previous session. */
    virtual CameraRecordingStatus recordingRequestStatus() const { return {}; }
    /** @brief Freeze value-only evidence before requesting OFF; performs no file I/O. */
    virtual void setStartupEvidence(const RecordingStartupEvidence &) noexcept {}
    virtual void useSessionControl(std::uint64_t stream) = 0;
    /** @brief Final shutdown waits for the serial controller's bounded close, never from OFF. */
    virtual void finishRecording() noexcept {}
    virtual void requestRecording(std::uint64_t tracking_round, bool enabled,
        RecordingEndReason reason = RecordingEndReason::UserOff) = 0;
};

#endif // PLATFORM_CAMERA_RECORDING_H
