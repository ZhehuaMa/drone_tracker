#ifndef DRONE_TRACKER_NODE_H
#define DRONE_TRACKER_NODE_H
#include <rclcpp/rclcpp.hpp>
#include <opencv2/opencv.hpp>

#include <sensor_msgs/msg/imu.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <nav_msgs/msg/odometry.hpp>
#include <vision_msgs/msg/detection2_d.hpp>
#include <mavros_msgs/msg/status_text.hpp>
#include <std_msgs/msg/header.hpp>
#include <std_msgs/msg/int8.hpp>

#include <queue>
#include <thread>
#include <mutex>
#include <tuple>
#include <functional>
#include <condition_variable>
#include <limits>
#include "camera_intrinsics.h"
#include "frame/startup_collector.h"
#ifdef DRONE_TRACKER_RK3576
#include "bag_session.h"
#include "recording/recording_manager.h"
#include "target_observation.h"
#include "diagnostics/client.h"
#else
#include <rosbag2_cpp/writer.hpp>
#endif

#include "hybrid_tracker.h"
#include "rotation_history.h"
#include "platform/camera_recording.h"
#include "platform/platform_factory.h"
#include "platform/cpu_affinity.h"
#include "osd/presenter.h"
#include "osd/ros_telemetry.h"
#include "offline/observer.h"
#ifdef DRONE_TRACKER_RK3576
#include "offline/config.h"
#endif

class StatusPublisher
{
public:
    StatusPublisher(rclcpp::Node &node, int hz=1, std::shared_ptr<offline::Observer> observer = {});
    ~StatusPublisher();
    bool publish(uint8_t severity, int count,const std::string& text, bool force=false);
private:
    rclcpp::Publisher<mavros_msgs::msg::StatusText>::SharedPtr status_pub_;
    rclcpp::TimerBase::SharedPtr status_timer_;
    std::mutex status_mtx_;
    std::queue<std::tuple<uint8_t, int, std::string>> status_queue_;
    int status_counter_ = -1;
    std::shared_ptr<offline::Observer> observer_{};
};
class DroneTrackerNode : public rclcpp::Node
{
public:
    explicit DroneTrackerNode(const rclcpp::NodeOptions &options = rclcpp::NodeOptions{},
        std::unique_ptr<PlatformFactory> factory = {},
        std::function<std::thread(std::function<void()>)> launcher = {},
        std::function<void(const char *)> recording_hook = {},
        std::unique_ptr<osd::DisplayBackend> display_backend = {},
        std::shared_ptr<offline::Observer> observer = {});
    ~DroneTrackerNode();

    /** @brief Later endpoint creation uses the same transport boundary as startup. */
    template<typename Message, typename... Args>
    auto create_publisher(Args &&...args) {
        using Result = decltype(rclcpp::Node::create_publisher<Message>(std::forward<Args>(args)...));
        Result result{};
        cpu_affinity::withRole(cpu_affinity::Role::RosTransport, [&] {
            result = rclcpp::Node::create_publisher<Message>(std::forward<Args>(args)...);
        });
        return result;
    }
    template<typename Message, typename... Args>
    auto create_subscription(Args &&...args) {
        using Result = decltype(rclcpp::Node::create_subscription<Message>(std::forward<Args>(args)...));
        Result result{};
        cpu_affinity::withRole(cpu_affinity::Role::RosTransport, [&] {
            result = rclcpp::Node::create_subscription<Message>(std::forward<Args>(args)...);
        });
        return result;
    }


    void run();
    void run(const builtin_interfaces::msg::Time &stamp);
    void stop();
    /** @brief Start capture only after construction succeeds; legacy inputs remain idle. */
    void startService();
    /** @brief Idempotent final service shutdown; OFF only requests a tracking stop. */
    void shutdown() noexcept;
    bool serviceFailed() const noexcept { return service_failed_.load(); }
    std::string serviceFailure() const;
    /** @brief Offline can acknowledge the owned diagnostic handshake before releasing inputs. */
    bool diagnosticsReady(std::uint32_t worker_pid) const noexcept;
    std::uint64_t diagnosticRunId() const noexcept;
    /** @brief Actual resolved calibration and its supplied/derived provenance, for execution evidence. */
    std::vector<std::pair<std::string, std::string>> intrinsicsMetadata() const;

private:
    friend struct DroneTrackerNodeTestAccess;
    DroneTrackerNode(cpu_affinity::Transition transition, const rclcpp::NodeOptions &options,
        std::unique_ptr<PlatformFactory> factory, std::function<std::thread(std::function<void()>)> launcher,
        std::function<void(const char *)> recording_hook, std::unique_ptr<osd::DisplayBackend> display_backend,
        std::shared_ptr<offline::Observer> observer);
    std::shared_ptr<offline::Observer> observer_{};
    void setupRos();
    void declare_parameters() {
#ifdef DRONE_TRACKER_RK3576
        offline::declareParameters(*this);
#else
        declare_parameter<std::string>("execution.mode", "Online");
#endif
        const auto &overrides{get_node_parameters_interface()->get_parameter_overrides()};
        for (const char *name : {"camera.cx", "camera.cy"}) {
            if (overrides.count(name)) {
                throw std::invalid_argument(std::string{name}
                    + " has been removed; remove it from ROS configuration because the image center is calculated");
            }
        }
        this->declare_parameter<std::string>("video_source", "0");
        this->declare_parameter<bool>("need_save", false);
        this->declare_parameter<std::string>("save_path", ".");
        this->declare_parameter<bool>("visualized_result", false);
        this->declare_parameter<bool>("use_history_timestamp", false);
        declare_parameter<std::string>("diagnostics.mode", "off");
        declare_parameter<std::string>("diagnostics.socket", "/run/drone_tracker/diagnostics.sock");
        declare_parameter<bool>("recording.enabled", false);
        declare_parameter<std::string>("recording.directory", "/var/lib/drone_tracker/recordings");
        declare_parameter<std::int64_t>("recording.bitrate_bps", CameraRecordingConfig::DEFAULT_BITRATE_BPS);
        declare_parameter<std::int64_t>("recording.segment_seconds", 60);
        declare_parameter<std::int64_t>("recording.sync_interval_ms", 1000);
        declare_parameter<std::int64_t>("recording.max_total_bytes", 21474836480LL);
        declare_parameter<std::int64_t>("recording.min_free_bytes", 5368709120LL);
        declare_parameter<bool>("osd.enabled", false);
        declare_parameter<bool>("osd.timing_enabled", false);
        declare_parameter<std::string>("osd.render_path", "cached-overlay");
        declare_parameter<std::string>("osd.drm_device", "/dev/dri/card0");
        declare_parameter<std::string>("osd.connector", "HDMI-A-1");
        declare_parameter<int>("osd.width", 720);
        declare_parameter<int>("osd.height", 480);
        declare_parameter<double>("osd.refresh_hz", 60.0);
        declare_parameter<int>("osd.frame_stale_ms", 1000);
        declare_parameter<int>("osd.telemetry_timeout_ms", 2000);
        declare_parameter<std::string>("osd.craft_name", "FPV");
        declare_parameter<int>("osd.battery_cells", 0);

#ifdef DRONE_TRACKER_RK3576
        try { recording::declareParameters(*this); }
        catch (const std::exception &error) { bag_config_error_ = error.what(); }
        declare_parameter<bool>("publish_prediction", false);
        declare_parameter<double>("los.rate_filter_tau", 0.12);
        this->declare_parameter<std::string>("tracker.yolo_engine", "");
        this->declare_parameter<std::string>("tracker.nano_backbone", "");
        this->declare_parameter<std::string>("tracker.nano_head", "");
#else
        this->declare_parameter<std::string>("tracker.yolo_engine", "drone_int8.engine");
        this->declare_parameter<std::string>("tracker.nano_backbone", "nanotrackv3_backbone_int8.engine");
        this->declare_parameter<std::string>("tracker.nano_head", "nanotrack_head_int8.engine");
#endif
        this->declare_parameter<std::string>("tracker.nano_template_backbone", "");
        this->declare_parameter<std::string>("tracker.nano_search_backbone", "");
        for (const auto *name : {"camera.fx", "camera.fy"}) {
            this->declare_parameter<double>(name, std::numeric_limits<double>::quiet_NaN());
        }

        this->declare_parameter<int>("tracker.yolo_target_class_id", 0);
        this->declare_parameter<float>("tracker.yolo_conf_threshold", 0.4f);
        this->declare_parameter<float>("tracker.yolo_nms_threshold", 0.4f);
        this->declare_parameter<int>("tracker.yolo_interval", 4);
        this->declare_parameter<float>("tracker.yolo_recall_relax_ratio", 1.0f);
        this->declare_parameter<float>("tracker.iou_reset_threshold", 0.4f);
        this->declare_parameter<float>("tracker.iou_calibrate_threshold", 0.8f);
        this->declare_parameter<float>("tracker.max_position_jump", 150.0f);
        this->declare_parameter<float>("tracker.max_size_jump_ratio", 2.0f);
        this->declare_parameter<float>("tracker.max_box_area_ratio", 0.8f);
        this->declare_parameter<float>("tracker.tracking_roi_scale_factor", 2.0f);
        this->declare_parameter<int>("tracker.lost_max_count", 5);
        this->declare_parameter<int>("tracker.frame_buffer_size", 30);
        this->declare_parameter<int>("tracker.jump_tolerance", 3);
        this->declare_parameter<bool>("tracker.enable_dcf", true);
        this->declare_parameter<bool>("tracker.dcf_fixed_template", true);
        this->declare_parameter<double>("tracker.dcf_learning_rate", 0.01);
        this->declare_parameter<double>("tracker.dcf_lambda", 0.0001);
        this->declare_parameter<double>("tracker.dcf_psr_thresh", 5.0);
        this->declare_parameter<double>("tracker.dcf_max_div_factor", 0.5);
        this->declare_parameter<double>("tracker.kf_r_pos", 4.0);
        this->declare_parameter<double>("tracker.kf_r_size", 4.0);
        this->declare_parameter<double>("tracker.kf_q_a", 5e4);
        this->declare_parameter<double>("tracker.kf_q_size", 1e3);

#ifdef DRONE_TRACKER_RK3576
        this->declare_parameter<std::string>("mv_camera.capture_mode", "");
        this->declare_parameter<std::string>("mv_camera.sensor_model", "ar0234");
        this->declare_parameter<double>("mv_camera.trigger_rate_hz", std::numeric_limits<double>::quiet_NaN());
        this->declare_parameter<std::string>("mv_camera.media_device", "");
        this->declare_parameter<std::string>("mv_camera.sensor_entity", "");
        this->declare_parameter<int>("mv_camera.buffer_count", 4);
#endif
        this->declare_parameter<int>("mv_camera.width_px", 1920);
        this->declare_parameter<int>("mv_camera.height_px", 1920);
        this->declare_parameter<bool>("mv_camera.flip", false);
        this->declare_parameter<bool>("mv_camera.mirror", false);
        this->declare_parameter<float>("mv_camera.pixel_size_um", 3.45f);
        this->declare_parameter<int>("mv_camera.fps", 30);
        this->declare_parameter<int>("mv_camera.output_width_px", 640);
        this->declare_parameter<int>("mv_camera.output_height_px", 640);
        this->declare_parameter<float>("mv_camera.focal_length_mm", 12.0f);
    }

    void setup(PlatformFactory &factory);
    void setupDisplay(std::unique_ptr<osd::DisplayBackend> backend);
    std::unique_ptr<osd::OsdPresenter> osd_presenter_{};
    std::unique_ptr<osd::OsdTelemetryAdapter> osd_telemetry_{};
    std::atomic<std::uint64_t> osd_round_{0};
    std::uint64_t osd_sequence_{};
    bool osd_failure_reported_{};
    osd::SteadyClock::time_point osd_last_report_{};
    std::atomic<std::uint64_t> osd_submit_calls_{0}, osd_submit_ns_{0}, osd_submit_max_ns_{0};
    void worker();
    bool admitStartupFrame(const FrameRef &frame);
    void freezeStartup(bool cancelled) noexcept;
    void dispatchFrames() noexcept;
    void continuousWorker() noexcept;
    bool takeTrackingFrame(FrameRef &frame, std::uint64_t &sequence, std::uint64_t &version);
    struct TrackingTask {
        FrameRef frame{};
        std::uint64_t round{}, sequence{}, version{};
    };
    bool continuous_preview_{}, desired_on_{}, ready_request_{}, service_started_{}, service_shutdown_{};
    std::atomic_bool service_running_{false}, service_failed_{false};
    std::string service_failure_{};
    builtin_interfaces::msg::Time desired_stamp_{};
    std::thread dispatcher_thread_{};
    std::condition_variable control_changed_{};
    std::optional<TrackingTask> tracking_pending_{};
    std::uint64_t stream_id_{}, source_sequence_{}, display_version_{}, dispatched_{}, tracking_replaced_{};
    std::shared_ptr<StartupCollector> startup_collector_{};
    RecordingRequest startup_request_{};
    bool startup_filter_{}, startup_fallback_{};
    std::uint64_t startup_withheld_{}, startup_rejected_{}, startup_replaced_{};
    FrameSourceStatus round_source_start_{};
    std::optional<FrameSourceStatus> round_source_end_{};
    std::uint64_t round_dispatched_start_{}, round_replaced_start_{};
    std::optional<std::pair<std::uint64_t, std::uint64_t>> round_dispatch_end_{};
    std::mutex acquisition_mutex_{};
    std::atomic<std::uint64_t> preview_submitted_{0}, paired_submitted_{0};
    void processFrames();
    void reportAcquisition(bool final);
    bool camera_input_{};
    std::atomic<std::uint64_t> consumed_frames_{0};
    std::chrono::steady_clock::time_point round_metrics_start_{};
    osd::PresentationCounters round_display_start_{};
    std::chrono::steady_clock::time_point last_acquisition_report_{};
    std::string last_camera_phase_{};
    void openRecording(const builtin_interfaces::msg::Time &stamp);
    void runWithTrigger(const builtin_interfaces::msg::Time &stamp,
        const std_msgs::msg::Header *trigger, std::int64_t receipt_ns);
    void stopWithTrigger(const std_msgs::msg::Header *trigger, std::int64_t receipt_ns);
    void sealRecording(const std::string &reason = "round_end") noexcept;
    void closeRecording() noexcept;
#ifndef DRONE_TRACKER_RK3576
    template<typename Message> void record(std::shared_ptr<Message> message, const std::string &topic,
                                           const rclcpp::Time &stamp, std::size_t bytes = sizeof(Message)) {
        std::lock_guard<std::mutex> lock{bag_mutex_};
        (void)bytes;
        if (!rosbag_writer_) { return; }
        try {
            if (recording_hook_) { recording_hook_("write"); }
            rosbag_writer_->write(*message, topic, stamp);
        } catch (const std::exception &error) {
            RCLCPP_ERROR(get_logger(), "Recording write failed: %s", error.what());
            recording_failed_ = true;
            running = false;
            wait_cv_.notify_all();
        }
    }
#endif
    enum class RunState { Idle, Starting, Running, Stopping };
    std::atomic<RunState> run_state_{RunState::Idle};
    mutable std::mutex control_mutex_{}; // 仅控制侧持有；worker 收尾不需要此锁。
    std::mutex bag_mutex_{};
#ifdef DRONE_TRACKER_RK3576
    std::mutex bag_status_mutex_{};
    BagSession::Status last_bag_status_{};
#endif
    std::function<void(const char *)> recording_hook_{};
    // 仅由验收入口设置；默认不采样，不改变生产话题或调度。
    std::function<void(std::int64_t, std::int64_t, bool)> update_timing_observer_{};
    std::mutex wait_mutex_{};
    std::condition_variable wait_cv_{};
    std::atomic_bool recording_failed_{false};
    std::string last_camera_recording_phase_{};
    std::function<std::thread(std::function<void()>)> launcher_{};
    rclcpp::node_interfaces::OnSetParametersCallbackHandle::SharedPtr parameter_guard_{};

    void imu_callback(const sensor_msgs::msg::Imu::SharedPtr msg);
    void odom_callback(const nav_msgs::msg::Odometry::SharedPtr msg);

    rclcpp::Subscription<sensor_msgs::msg::Imu>::SharedPtr gimbal_sub_;
    rclcpp::Subscription<std_msgs::msg::Header>::SharedPtr trigger_sub_;
    rclcpp::Subscription<nav_msgs::msg::Odometry>::SharedPtr odom_sub_;

    rclcpp::Publisher<vision_msgs::msg::Detection2D>::SharedPtr detection_pub_;
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr image_pub_;
    rclcpp::Publisher<std_msgs::msg::Int8>::SharedPtr tracker_state_pub_;

#ifdef DRONE_TRACKER_RK3576
    // Accessed only under control_mutex_; pose history has its own copy boundary.
    std::unique_ptr<TargetObservationBuilder> observation_builder_{};
    bool publish_prediction_{}, observation_active_{}, off_notified_{};
    std::uint64_t observation_sequence_{}, observation_generation_{};
    void publishObservations(const cv::Rect2d *box, std::int64_t stamp_ns,
        const cv::Matx33d *rotation, bool reset_los, diagnostics::Event event, bool control);
    void notifyObservationOff();
    rclcpp::Publisher<geometry_msgs::msg::TwistStamped>::SharedPtr los_pub_{};
    void reportBagStatus(const BagSession::Status &status);
    std::unique_ptr<recording::RecordingManager> recording_manager_{};
    std::string bag_config_error_{};
    std::unique_ptr<diagnostics::Client> diagnostic_client_{};
    rclcpp::TimerBase::SharedPtr diagnostic_timer_{};
    std::uint64_t diagnostic_last_report_{};
#else
    std::unique_ptr<rosbag2_cpp::Writer> rosbag_writer_{};
#endif
    std::string recording_config_error_{};
    std::unique_ptr<StatusPublisher> status_publisher_;

    std::shared_ptr<HybridTracker> tracker_;
    std::unique_ptr<FrameSource> mv_camera_;

    int interval_ms_ = 1;
    bool enable_image_output_ = false;
    bool use_history_timestamp_ = false;

    CameraIntrinsics cam_intrinsics_;

    // 云台旋转历史：(ts, R_cam)，为跟踪器 KF 提供帧时刻/当前时刻的相机旋转。
    // 订阅回调在触发 ON 之前就持续积累，保证启动时历史已就绪。
    RotationHistory gimbal_history_;
    mutable std::mutex gimbal_mtx_;

    std::atomic<std::uint64_t> round_number_{0};
    std::thread worker_thread_;
    std::atomic_bool running = false;
    int8_t last_tracker_state = -1;
};
#endif // DRONE_TRACKER_NODE_H
