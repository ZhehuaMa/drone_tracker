#include "drone_tracker_node.h"
#include "diagnostics/recorder.h"
#include "diagnostics/publication.h"
#include "diagnostics/measurement.h"

#include <unordered_map>
#include <algorithm>
#include <filesystem>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

#include "platform/frame_source_ops.h"
#include "platform/cpu_affinity.h"
#ifdef DRONE_TRACKER_RK3576
#include "platform/file_identity.h"
#endif
#include "osd/config.h"
#ifdef DRONE_TRACKER_HAS_OSD
#include "platform/rk3576/osd/hdmi_backend.h"
#endif

#include <ament_index_cpp/get_package_share_directory.hpp>
#include <cv_bridge/cv_bridge.h>

using namespace std::chrono_literals;

static const std::string TOPIC_GIMBAL = "/fpv/gimbal";
static const std::string TOPIC_ODOM = "/fpv/odom";
static const std::string TOPIC_TARGET_BBOX = "/fpv/target_bbox";
static const std::string TOPIC_TRACKER_IMAGE = "/fpv/tracker_image";
static const std::string TOPIC_TRACKER_STATE =  "/fpv/tracker_state";
static const std::string TOPIC_TRACKER_TRIGGER = "/fpv/tracker_trigger";

DroneTrackerNode::DroneTrackerNode(const rclcpp::NodeOptions &options,
    std::unique_ptr<PlatformFactory> factory,
    std::function<std::thread(std::function<void()>)> launcher, std::function<void(const char *)> recording_hook,
    std::unique_ptr<osd::DisplayBackend> display_backend, std::shared_ptr<offline::Observer> observer)
    : DroneTrackerNode(cpu_affinity::enter(cpu_affinity::Role::RosTransport), options,
        std::move(factory), std::move(launcher), std::move(recording_hook), std::move(display_backend),
        std::move(observer)) {}

DroneTrackerNode::DroneTrackerNode(cpu_affinity::Transition transition, const rclcpp::NodeOptions &options,
    std::unique_ptr<PlatformFactory> factory, std::function<std::thread(std::function<void()>)> launcher,
    std::function<void(const char *)> recording_hook, std::unique_ptr<osd::DisplayBackend> display_backend,
    std::shared_ptr<offline::Observer> observer)
    try : Node("drone_tracker_node", options), recording_hook_{std::move(recording_hook)},
        launcher_{std::move(launcher)}, observer_{std::move(observer)} {
    if (!launcher_) {
        launcher_ = [](std::function<void()> work) { return std::thread{std::move(work)}; };
    }
    declare_parameters();
    const auto execution_mode{get_parameter("execution.mode").as_string()};
    if (execution_mode != "Online" && execution_mode != "Offline") {
        throw std::invalid_argument("execution.mode must be Online or Offline");
    }
    if (execution_mode == "Online") { setupDisplay(std::move(display_backend)); }
    setupRos();
    cpu_affinity::initializeControl();
    if (!factory) { factory = CreatePlatformFactory(); }
    setup(*factory);
    const auto diagnostic_mode{get_parameter("diagnostics.mode").as_string()};
    if (diagnostic_mode != "off" && diagnostic_mode != "basic" && diagnostic_mode != "detail") {
        throw std::invalid_argument("diagnostics.mode must be off/basic/detail");
    }
#ifdef DRONE_TRACKER_RK3576
    if (diagnostic_mode != "off") {
        diagnostic_client_ = std::make_unique<diagnostics::Client>();
        std::ostringstream identity{};
        identity << "{\"mode\":" << std::quoted(diagnostic_mode);
        auto fingerprint{[](const std::string &path) {
            try { return recordingFileIdentity(path); } catch (...) { return std::string{"unknown"}; }
        }};
        identity << ",\"program_sha256\":" << std::quoted(fingerprint("/proc/self/exe"));
        std::ifstream board_file{"/proc/device-tree/model", std::ios::binary};
        std::string board{std::istreambuf_iterator<char>{board_file}, {}};
        board.erase(std::remove(board.begin(), board.end(), '\0'), board.end());
        identity << ",\"board\":" << std::quoted(board.empty() ? "unknown" : board);
        identity << ",\"config\":{";
        bool first{true};
        for (const auto &name : list_parameters({}, 10).names) {
            if (name == "camera.fx" || name == "camera.fy") { continue; }
            if (!first) { identity << ','; } first = false;
            identity << std::quoted(name) << ':' << std::quoted(get_parameter(name).value_to_string());
        }
        for (const auto &entry : intrinsicsMetadata()) {
            if (!first) { identity << ','; } first = false;
            identity << std::quoted(entry.first) << ':' << std::quoted(entry.second);
        }
        identity << "},\"models\":{";
        first = true;
        for (const char *name : {"tracker.yolo_engine", "tracker.nano_template_backbone", "tracker.nano_search_backbone", "tracker.nano_head"}) {
            if (!first) { identity << ','; } first = false;
            auto path{std::filesystem::path{get_parameter(name).as_string()}};
            if (path.is_relative()) { path = std::filesystem::path{ament_index_cpp::get_package_share_directory("drone_tracker")} / "models" / path; }
            identity << std::quoted(name) << ":{\"path\":" << std::quoted(path.string())
                << ",\"sha256\":" << std::quoted(fingerprint(path.string())) << '}';
        }
        identity << "}}";
        const bool prepared{diagnostic_client_->prepare(diagnostic_mode == "detail" ? diagnostics::Mode::Detail
            : diagnostics::Mode::Basic, get_parameter("diagnostics.socket").as_string(), 0, identity.str())};
        if (!prepared) { RCLCPP_WARN(get_logger(), "Diagnostics unavailable; healthy tracking continues"); }
        diagnostic_timer_ = create_wall_timer(std::chrono::seconds{1}, [this] {
            diagnostic_client_->reconnect();
            const auto *region{diagnostic_client_->region()};
            if (!region) { return; }
            const auto now{diagnostics::monotonicNs()};
            const auto oldest{region->oldest_unsynced_ns.load(std::memory_order_acquire)};
            const auto sync_start{region->sync_started_ns.load(std::memory_order_acquire)};
            const auto sync_end{region->sync_finished_ns.load(std::memory_order_acquire)};
            const auto lag{oldest ? now - oldest : (sync_start > sync_end ? now - sync_start : 0)};
            std::array<std::uint64_t, diagnostics::PRODUCERS> generated{}, written{}, synced{}, dropped{};
            for (std::size_t index{}; index < diagnostics::PRODUCERS; ++index) {
                const auto &position{region->producers[index].position};
                generated[index] = position.generated.load(); written[index] = position.written.load();
                synced[index] = position.synced.load(); dropped[index] = position.dropped.load();
            }
            RCLCPP_INFO(get_logger(),
                "Diagnostics degraded=%d error=%u unsynced_age_ns=%lu synced_known=%d "
                "generated=%lu,%lu,%lu,%lu written=%lu,%lu,%lu,%lu synced=%lu,%lu,%lu,%lu dropped=%lu,%lu,%lu,%lu",
                region->error.load() != 0 || lag > 500000000 || region->consumer_pid.load() == 0,
                region->error.load(), static_cast<unsigned long>(lag), sync_end != 0,
                generated[0], generated[1], generated[2], generated[3], written[0], written[1], written[2], written[3],
                synced[0], synced[1], synced[2], synced[3], dropped[0], dropped[1], dropped[2], dropped[3]);
        });
    }
#else
    if (diagnostic_mode != "off") { throw std::invalid_argument("Diagnostics backend requires rk3576"); }
#endif
#ifdef DRONE_TRACKER_RK3576
    continuous_preview_ = camera_input_ && get_parameter("osd.enabled").as_bool();
#endif
    parameter_guard_ = add_on_set_parameters_callback([](const std::vector<rclcpp::Parameter> &parameters) {
        rcl_interfaces::msg::SetParametersResult result{};
        result.successful = true;
        for (const auto &parameter : parameters) {
            const auto &name{parameter.get_name()};
            if (name.rfind("diagnostics.", 0) == 0) {
                result.successful = false; result.reason = "Diagnostics startup configuration cannot change at runtime";
                break;
            }
            if (name.rfind("recording.", 0) == 0 || name.rfind("bag.", 0) == 0) {
                result.successful = false;
                result.reason = "Recording startup parameters cannot change at runtime; restart the node: " + name;
                break;
            }
            if (name.rfind("osd.", 0) == 0) {
                result.successful = false;
                result.reason = "OSD startup parameters cannot change at runtime: " + name;
                break;
            }
            if (name.rfind("camera.", 0) == 0 || name == "mv_camera.focal_length_mm"
                || name == "mv_camera.pixel_size_um" || name == "mv_camera.width_px"
                || name == "mv_camera.height_px" || name == "mv_camera.output_width_px"
                || name == "mv_camera.output_height_px") {
                result.successful = false;
                result.reason = "Camera geometry is fixed at startup; restart the node to apply it: " + name;
                break;
            }
#ifdef DRONE_TRACKER_RK3576
            if (name == "mv_camera.sensor_model") {
                result.successful = false;
                result.reason = "mv_camera.sensor_model cannot change at runtime; restart the node to apply it";
                break;
            }
            if (name == "publish_prediction" || name == "los.rate_filter_tau"
                || name == "use_sim_time" || name == "use_history_timestamp" || name == "video_source"
                || name == "need_save" || name == "save_path" || name == "visualized_result"
                || name.rfind("tracker.", 0) == 0 || name.rfind("camera.", 0) == 0
                || name.rfind("mv_camera.", 0) == 0) {
                result.successful = false;
                result.reason = "RK3576 startup configuration is fixed; restart the node to apply it; system clock only: "
                    + name;
                break;
            }
#endif
        }
        return result;
    });
    transition.release();
} catch (...) {
    transition.restoreAfterFailure(std::current_exception());
}

DroneTrackerNode::~DroneTrackerNode() {
    shutdown();
    tracker_.reset();
#ifdef DRONE_TRACKER_RK3576
    diagnostic_timer_.reset();
    if (diagnostic_client_ && !diagnostic_client_->finish()) {
        RCLCPP_WARN(get_logger(), "Diagnostics finalization incomplete after bounded wait");
        if (observer_ && observer_->failure) { observer_->failure("Diagnostic finalization incomplete"); }
    }
#endif
}

bool DroneTrackerNode::diagnosticsReady(std::uint32_t worker_pid) const noexcept {
#ifdef DRONE_TRACKER_RK3576
    const auto *region{diagnostic_client_ ? diagnostic_client_->region() : nullptr};
    if (!region || region->version != diagnostics::FORMAT_VERSION
        || region->consumer_pid.load() != worker_pid || region->error.load()) { return false; }
    for (const auto &producer : region->producers) {
        if (producer.position.dropped.load()) { return false; }
    }
    return true;
#else
    (void)worker_pid;
    return false;
#endif
}

std::uint64_t DroneTrackerNode::diagnosticRunId() const noexcept {
#ifdef DRONE_TRACKER_RK3576
    const auto *region{diagnostic_client_ ? diagnostic_client_->region() : nullptr};
    return region ? region->run_id : 0;
#else
    return 0;
#endif
}

void DroneTrackerNode::run() { run(static_cast<builtin_interfaces::msg::Time>(now())); }

void DroneTrackerNode::run(const builtin_interfaces::msg::Time &stamp) {
    runWithTrigger(stamp, nullptr, 0);
}

void DroneTrackerNode::runWithTrigger(const builtin_interfaces::msg::Time &stamp,
    const std_msgs::msg::Header *trigger, std::int64_t receipt_ns) {
    std::lock_guard<std::mutex> control{control_mutex_};
#ifdef DRONE_TRACKER_RK3576
    // Finite-input cleanup can finish concurrently. Use one state for forwarding and the start decision.
    const auto state_before_start{run_state_.load()};
    if (trigger && recording_manager_) {
        const bool defer_on{continuous_preview_
            ? service_started_ && !service_shutdown_ && service_running_
                && (state_before_start != RunState::Running || !desired_on_ || !running)
            : state_before_start == RunState::Idle};
        recording_manager_->observeTrigger(*trigger, receipt_ns, defer_on);
    }
    if (recording_manager_) {
        try { recording_manager_->startExecutor(); }
        catch (const std::exception &error) {
            RCLCPP_ERROR(get_logger(), "Bag executor unavailable: %s; tracking continues", error.what());
            recording_manager_.reset();
        }
    }
#else
    (void)trigger;
    (void)receipt_ns;
#endif
    if (continuous_preview_) {
        if (!service_started_ || service_shutdown_) { return; }
        if (!desired_on_) { desired_stamp_ = stamp; }
        desired_on_ = true;
        osd_presenter_->showTrigger(osd_round_, true);
        control_changed_.notify_all();
        return;
    }
#ifdef DRONE_TRACKER_RK3576
    if (state_before_start != RunState::Idle) {
#else
    if (run_state_.load() != RunState::Idle) {
#endif
        if (osd_presenter_) { osd_presenter_->showTrigger(osd_round_, true); }
        return;
    }
    if (worker_thread_.joinable()) { worker_thread_.join(); }
    run_state_ = RunState::Starting;
    RCLCPP_INFO(get_logger(), "Round starting");
    recording_failed_ = false;
#ifdef DRONE_TRACKER_RK3576
    {
        std::lock_guard<std::mutex> lock{bag_status_mutex_};
        last_bag_status_ = {};
    }
#endif
    try {
        tracker_->finishRound();
        tracker_->reset();
#ifdef DRONE_TRACKER_RK3576
        observation_builder_->reset();
        observation_sequence_ = 0;
        observation_active_ = true;
        off_notified_ = false;
#endif
        last_tracker_state = -1;
        consumed_frames_ = 0;
        last_acquisition_report_ = std::chrono::steady_clock::now();
        round_metrics_start_ = last_acquisition_report_;
        round_display_start_ = osd_presenter_ ? osd_presenter_->counters() : osd::PresentationCounters{};
        last_camera_phase_.clear();
        last_camera_recording_phase_.clear();
        running = true;
        if (osd_presenter_) {
            osd_round_ = osd_presenter_->beginRound();
            osd_presenter_->showTrigger(osd_round_, true);
            osd_sequence_ = 0;
        }
        openRecording(stamp);
        diagnostics::current_round.store(round_number_ + 1, std::memory_order_release);
#ifdef DRONE_TRACKER_RK3576
        if (diagnostic_client_ && diagnostic_client_->region()) {
            diagnostic_client_->region()->round_id.store(round_number_ + 1, std::memory_order_release);
        }
#endif
        worker_thread_ = cpu_affinity::start(cpu_affinity::Role::Tracking, [this] { worker(); },
            launcher_, ++round_number_);
        if (!worker_thread_.joinable()) { throw std::runtime_error("Thread launcher returned no worker"); }
    } catch (const std::exception &error) {
        running = false;
        if (osd_presenter_) { osd_presenter_->endRound(osd_round_, osd::DisplayStatus::InputFailure); }
#ifdef DRONE_TRACKER_RK3576
        if (recording_manager_) { recording_manager_->cancelPendingStart(); }
#endif
        sealRecording("round_start_failure");
        closeRecording();
        run_state_ = RunState::Idle;
        RCLCPP_ERROR(get_logger(), "Round start failed: %s", error.what());
    }
}

void DroneTrackerNode::stop() {
    stopWithTrigger(nullptr, 0);
}

void DroneTrackerNode::stopWithTrigger(const std_msgs::msg::Header *trigger, std::int64_t receipt_ns) {
    const auto before{std::chrono::steady_clock::now()};
    std::unique_lock<std::mutex> control{control_mutex_};
#ifdef DRONE_TRACKER_RK3576
    if (trigger && recording_manager_) {
        recording_manager_->observeTrigger(*trigger, receipt_ns);
        if (recording_hook_) { recording_hook_("off_forwarded"); }
    }
    if (recording_manager_) { recording_manager_->cancelPendingStart(); }
#else
    (void)trigger;
    (void)receipt_ns;
#endif
    if (continuous_preview_) {
        desired_on_ = false;
        running = false;
        ready_request_ = false;
        if (!round_source_end_) {
            round_source_end_ = mv_camera_->status();
            round_dispatch_end_ = std::make_pair(dispatched_, tracking_replaced_);
        }
        std::optional<TrackingTask> discarded{};
        discarded.swap(tracking_pending_);
        display_version_ = osd_presenter_->controlTracking(osd_round_, osd::TrackingPhase::Idle);
        osd_presenter_->showTrigger(osd_round_, false);
        freezeStartup(true);
        if (auto recording = mv_camera_->recordingControl()) { recording->requestRecording(osd_round_, false); }
#ifdef DRONE_TRACKER_RK3576
        notifyObservationOff();
#endif
        sealRecording("user_off");
        control_changed_.notify_all();
        RCLCPP_INFO(get_logger(), "Tracking OFF accepted stream=%lu round=%lu accept_us=%ld video=running",
            static_cast<unsigned long>(stream_id_), static_cast<unsigned long>(osd_round_), static_cast<long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - before).count()));
        control.unlock();
        return;
    }
    if (osd_presenter_) {
        osd_presenter_->endRound(osd_round_, osd::DisplayStatus::Stopped);
        osd_presenter_->showTrigger(osd_round_, false);
    }
    running = false;
    wait_cv_.notify_all();
#ifdef DRONE_TRACKER_RK3576
    notifyObservationOff();
#endif
    sealRecording("user_off");
    // A worker can be waiting at the publication boundary when OFF arrives.
    control.unlock();
    if (worker_thread_.joinable()) { worker_thread_.join(); }
    if (camera_input_) {
        RCLCPP_INFO(get_logger(), "Node OFF total_us=%ld", static_cast<long>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - before).count()));
    }
}

std::string DroneTrackerNode::serviceFailure() const {
    std::lock_guard<std::mutex> lock{control_mutex_};
    return service_failure_;
}
void DroneTrackerNode::startService() {
#ifdef DRONE_TRACKER_RK3576
    if (recording_manager_) {
        try { recording_manager_->startExecutor(); }
        catch (const std::exception &error) {
            RCLCPP_ERROR(get_logger(), "Bag executor unavailable: %s; tracking continues", error.what());
            recording_manager_.reset();
        }
    }
#endif
    if (!continuous_preview_) { return; }
    {
        std::lock_guard<std::mutex> lock{control_mutex_};
        if (service_started_) { return; }
        if (service_shutdown_) { throw std::logic_error("Service already shut down"); }
        service_started_ = true;
        stream_id_ = 1;
        osd_presenter_->beginStream(stream_id_);
        display_version_ = osd_presenter_->controlTracking(0, osd::TrackingPhase::Idle);
    }
    try {
        if (auto recording = mv_camera_->recordingControl()) { recording->useSessionControl(stream_id_); }
        if (!mv_camera_->start()) { throw std::runtime_error("Camera service start failed: " + mv_camera_->status().reason); }
        service_running_ = true;
        round_metrics_start_ = std::chrono::steady_clock::now();
        dispatcher_thread_ = cpu_affinity::start(cpu_affinity::Role::Capture,
            [this] { dispatchFrames(); }, launcher_, stream_id_);
        if (!dispatcher_thread_.joinable()) { throw std::runtime_error("No frame dispatcher thread"); }
        worker_thread_ = cpu_affinity::start(cpu_affinity::Role::Tracking,
            [this] { continuousWorker(); }, launcher_);
        if (!worker_thread_.joinable()) { throw std::runtime_error("No tracking service thread"); }
        RCLCPP_INFO(get_logger(), "Camera service started stream=%lu dispatcher_role=Capture tracking=OFF recording=OFF",
            static_cast<unsigned long>(stream_id_));
    } catch (...) {
        shutdown();
        throw;
    }
}
void DroneTrackerNode::shutdown() noexcept {
#ifdef DRONE_TRACKER_RK3576
    if (recording_manager_) {
        {
            std::lock_guard<std::mutex> lock{control_mutex_};
            // Freeze the accepted control intent before callback-executor shutdown can yield to a prepared worker.
            desired_on_ = false;
            running = false;
            ready_request_ = false;
            notifyObservationOff();
            recording_manager_->cancelPendingStart();
            sealRecording("service_exit");
        }
        try { if (recording_hook_) { recording_hook_("after_recording_seal"); } }
        catch (...) { /* Test synchronization cannot prevent final shutdown. */ }
        recording_manager_->stopExecutor();
    }
#endif
    if (continuous_preview_) {
        std::optional<TrackingTask> discarded{};
        {
            std::lock_guard<std::mutex> lock{control_mutex_};
            if (service_shutdown_) { return; }
            service_shutdown_ = true;
            desired_on_ = false;
            ready_request_ = false;
            running = false;
            service_running_ = false;
            discarded.swap(tracking_pending_);
            if (osd_presenter_) { osd_presenter_->endStream(stream_id_, osd::DisplayStatus::Stopped); }
            if (mv_camera_) {
                freezeStartup(true);
                if (auto recording = mv_camera_->recordingControl()) { recording->requestRecording(osd_round_, false, RecordingEndReason::ServiceExit); }
            }
            sealRecording("service_exit");
        }
        control_changed_.notify_all();
        if (mv_camera_ && !mv_camera_->stop()) {
            std::lock_guard<std::mutex> lock{control_mutex_};
            service_failure_ = "Camera shutdown failed: " + mv_camera_->status().reason;
            service_failed_ = true;
        }
        if (dispatcher_thread_.joinable()) { dispatcher_thread_.join(); }
        if (worker_thread_.joinable()) { worker_thread_.join(); }
        if (tracker_) { tracker_->finishRound(); }
        if (mv_camera_) {
            if (auto recording = mv_camera_->recordingControl()) { recording->finishRecording(); }
        }
        closeRecording();
        reportAcquisition(true);
    } else {
        stop();
        if (mv_camera_) { mv_camera_->stop(); }
        closeRecording();
    }
#ifdef DRONE_TRACKER_RK3576
    if (recording_manager_) { recording_manager_->stopExecutor(); }
#endif
    osd_telemetry_.reset();
    if (osd_presenter_) { osd_presenter_->shutdown(); osd_presenter_->reportTiming(); }
}
bool DroneTrackerNode::admitStartupFrame(const FrameRef &frame) {
    // Caller holds control_mutex_. A terminal request opens only future live dispatch.
    if (!startup_filter_) { return true; }
    if (auto control = mv_camera_->recordingControl()) {
        const auto status{control->recordingRequestStatus()};
        if (status.request.matches(startup_request_) && status.terminal) {
            startup_filter_ = false;
            startup_fallback_ = true;
            RCLCPP_WARN(get_logger(), "Startup video coverage unavailable: %s", status.reason.c_str());
            return true;
        }
    }
    const auto receipt{frame->recordingReceipt()};
    return receipt.acceptedFor(startup_request_) && receipt.capture_id
        && receipt.timestamp_us == frame->timestampUs()
        && receipt.capture_id == frame->diagnosticIdentity().capture_id;
}
void DroneTrackerNode::freezeStartup(bool cancelled) noexcept {
    // Lock order: control_mutex_, then collector mutex. Hooks take only collector mutex.
    if (!startup_collector_) { return; }
    const auto evidence{startup_collector_->freeze(cancelled, startup_fallback_, startup_withheld_,
                                                 startup_rejected_, startup_replaced_)};
    if (auto control = mv_camera_->recordingControl()) { control->setStartupEvidence(evidence); }
    RCLCPP_INFO(get_logger(), "Startup evidence round=%lu yolo=%lu initialization=%lu withheld=%lu "
        "rejected=%lu replaced=%lu fallback=%d cancelled=%d",
        static_cast<unsigned long>(evidence.request.round),
        static_cast<unsigned long>(evidence.first_yolo.capture_id),
        static_cast<unsigned long>(evidence.first_initialization.capture_id),
        static_cast<unsigned long>(evidence.dispatch_withheld),
        static_cast<unsigned long>(evidence.dispatch_rejected),
        static_cast<unsigned long>(evidence.pending_replaced), evidence.fallback, evidence.cancelled);
}
void DroneTrackerNode::dispatchFrames() noexcept {
    // Dispatcher has its own ring; OFF notifications use the control producer concurrently.
    diagnostics::current_producer = diagnostics::Producer::Dispatcher;
    try {
        while (service_running_) {
            FrameRef frame{};
            if (!waitForLatestFrame(*mv_camera_, frame, 20ms, [] {})) {
                const auto source{mv_camera_->status()};
                if (source.state == FrameSourceState::Running) { continue; }
                if (!service_running_) { break; }
                throw std::runtime_error("Camera stream failed: " + source.reason);
            }
            std::optional<TrackingTask> replaced{};
            std::optional<osd::PresentationPacket> preview{};
            {
                std::lock_guard<std::mutex> lock{control_mutex_};
                if (!service_running_) { break; }
                const auto sequence{++source_sequence_};
                ++dispatched_;
                const bool admitted{desired_on_ && running && admitStartupFrame(frame)};
                if (desired_on_ && running && !admitted) {
                    ++startup_withheld_;
                    if (frame->recordingReceipt().disposition == RecordingDisposition::Rejected) { ++startup_rejected_; }
                }
                if (admitted && startup_collector_) { startup_collector_->eligible(); }
                if (ready_request_ && admitted) {
                    ready_request_ = false;
                    display_version_ = osd_presenter_->controlTracking(osd_round_, osd::TrackingPhase::Running,
                        sequence - 1);
                    run_state_ = RunState::Running;
                    control_changed_.notify_all();
                }
                if (run_state_ == RunState::Running && admitted) {
                    if (tracking_pending_) {
                        ++tracking_replaced_;
                        if (startup_filter_) { ++startup_replaced_; }
                    }
                    replaced.swap(tracking_pending_);
                    tracking_pending_ = TrackingTask{frame, osd_round_, sequence, display_version_};
                    control_changed_.notify_all();
                } else if (run_state_ != RunState::Running || !desired_on_ || !running) {
                    osd::PresentationPacket packet{frame, osd_round_, sequence, frame->timestampUs(), std::nullopt, {}};
                    packet.stream = stream_id_; packet.source_sequence = sequence;
                    packet.control_version = display_version_; packet.kind = osd::PacketKind::Preview;
                    preview = std::move(packet);
                }
            }
            if (replaced) {
                auto skipped{diagnostics::event(diagnostics::Type::FrameSkip, diagnostics::Reason::LatestSkip)};
                skipped.frame = replaced->frame->diagnosticIdentity();
                skipped.frame_time_us = replaced->frame->timestampUs();
                skipped.flags |= diagnostics::FrameTimeKnown;
                diagnostics::emit(skipped);
            }
            if (preview && osd_presenter_->submit(std::move(*preview))) { ++preview_submitted_; }
            reportAcquisition(false);
        }
    } catch (const std::exception &error) {
        {
            std::lock_guard<std::mutex> lock{control_mutex_};
            service_failure_ = error.what();
            service_failed_ = true;
            service_running_ = false;
            desired_on_ = false;
            running = false;
            freezeStartup(true);
            if (auto recording = mv_camera_->recordingControl()) { recording->requestRecording(osd_round_, false, RecordingEndReason::CameraFailure); }
#ifdef DRONE_TRACKER_RK3576
            if (recording_manager_) { recording_manager_->cancelPendingStart(); }
#endif
            sealRecording("camera_failure");
            osd_presenter_->endStream(stream_id_, osd::DisplayStatus::InputFailure);
        }
        RCLCPP_ERROR(get_logger(), "Video service failed: %s", error.what());
        control_changed_.notify_all();
    }
}
bool DroneTrackerNode::takeTrackingFrame(FrameRef &frame, std::uint64_t &sequence, std::uint64_t &version) {
    std::optional<TrackingTask> task{};
    {
        std::unique_lock<std::mutex> lock{control_mutex_};
        control_changed_.wait_for(lock, 20ms, [this] { return !running || tracking_pending_; });
        if (!running || !tracking_pending_) { return false; }
        task.swap(tracking_pending_);
        if (!desired_on_ || task->round != osd_round_ || task->version != display_version_
            || !admitStartupFrame(task->frame)) { return false; }
    }
    frame = std::move(task->frame);
    sequence = task->sequence;
    version = task->version;
    return true;
}
void DroneTrackerNode::continuousWorker() noexcept {
    diagnostics::current_producer = diagnostics::Producer::Node;
    while (service_running_) {
        builtin_interfaces::msg::Time stamp{};
        {
            std::unique_lock<std::mutex> lock{control_mutex_};
            control_changed_.wait(lock, [this] { return !service_running_ || desired_on_; });
            if (!service_running_) { break; }
            stamp = desired_stamp_;
            ++round_number_;
            osd_round_ = round_number_.load();
            diagnostics::current_round.store(osd_round_, std::memory_order_release);
#ifdef DRONE_TRACKER_RK3576
            if (diagnostic_client_ && diagnostic_client_->region()) {
                diagnostic_client_->region()->round_id.store(osd_round_, std::memory_order_release);
            }
#endif
            round_source_start_ = mv_camera_->status();
            round_source_end_.reset();
            round_dispatch_end_.reset();
            round_dispatched_start_ = dispatched_;
            round_replaced_start_ = tracking_replaced_;
            running = true;
            run_state_ = RunState::Starting;
            display_version_ = osd_presenter_->controlTracking(osd_round_, osd::TrackingPhase::Starting);
        }
        auto round{diagnostics::event(diagnostics::Type::RoundStart)};
        round.prediction_us = now().nanoseconds() / 1000;
        round.flags |= diagnostics::PredictionKnown;
        diagnostics::emit(round);
        round.type = diagnostics::Type::ClockRelation;
        diagnostics::emit(round);
        bool failed{};
        try {
            tracker_->finishRound();
            tracker_->reset();
            last_tracker_state = -1;
            consumed_frames_ = 0;
            {
                std::lock_guard<std::mutex> metrics{acquisition_mutex_};
                round_metrics_start_ = std::chrono::steady_clock::now();
                round_display_start_ = osd_presenter_->counters();
            }
#ifdef DRONE_TRACKER_RK3576
            if (recording_manager_ && recording_hook_) { recording_hook_("before_round_open"); }
#endif
            {
                std::lock_guard<std::mutex> lock{control_mutex_};
                if (running && desired_on_) {
#ifdef DRONE_TRACKER_RK3576
                    observation_builder_->reset();
                    observation_sequence_ = 0;
                    observation_active_ = true;
                    off_notified_ = false;
#endif
                    openRecording(stamp);
                    if (auto recording = mv_camera_->recordingControl()) {
                        recording->requestRecording(osd_round_, true);
                        startup_request_ = recording->recordingRequestStatus().request;
                    }
                    startup_filter_ = camera_input_ && get_parameter("recording.enabled").as_bool()
                        && startup_request_.generation != 0;
                    startup_fallback_ = false;
                    startup_withheld_ = 0; startup_rejected_ = 0; startup_replaced_ = 0;
                    if (startup_filter_) {
                        RecordingStartupEvidence evidence{};
                        evidence.request = startup_request_;
                        evidence.on_mono_us = diagnostics::monotonicNs() / 1000;
                        startup_collector_ = std::make_shared<StartupCollector>(evidence);
                        tracker_->setSourceObserver([collector = startup_collector_](bool initialization,
                                                                                   const AlgorithmSource &source) {
                            collector->observe(initialization, source);
                        });
                    } else {
                        startup_collector_.reset();
                        tracker_->setSourceObserver({});
                    }
                    ready_request_ = true;
                }
            }
            control_changed_.notify_all();
            processFrames();
        } catch (const std::exception &error) {
            failed = true;
            RCLCPP_ERROR(get_logger(), "Tracking failed: %s; preview continues", error.what());
        }
        const auto cleanup{std::chrono::steady_clock::now()};
        std::optional<TrackingTask> discarded{};
        {
            std::lock_guard<std::mutex> lock{control_mutex_};
            running = false;
            ready_request_ = false;
            if (failed) {
                desired_on_ = false;
#ifdef DRONE_TRACKER_RK3576
                if (recording_manager_) { recording_manager_->cancelPendingStart(); }
#endif
            }
            if (!round_source_end_) {
            round_source_end_ = mv_camera_->status();
            round_dispatch_end_ = std::make_pair(dispatched_, tracking_replaced_);
        }
            run_state_ = RunState::Stopping;
            discarded.swap(tracking_pending_);
            display_version_ = osd_presenter_->controlTracking(osd_round_,
                failed ? osd::TrackingPhase::Failed : osd::TrackingPhase::Idle);
            freezeStartup(true);
            if (auto recording = mv_camera_->recordingControl()) { recording->requestRecording(osd_round_, false,
                failed ? RecordingEndReason::TrackingFailure : RecordingEndReason::UserOff); }
            sealRecording(failed ? "tracking_failure" : "round_end");
        }
        tracker_->finishRound();
        closeRecording();
        reportAcquisition(true);
        RCLCPP_INFO(get_logger(), "Tracking cleanup complete stream=%lu round=%lu model_bag_wait_us=%ld",
            static_cast<unsigned long>(stream_id_), static_cast<unsigned long>(osd_round_), static_cast<long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - cleanup).count()));
        diagnostics::emit(diagnostics::event(diagnostics::Type::RoundEnd));
        run_state_ = RunState::Idle;
    }
}

void DroneTrackerNode::openRecording(const builtin_interfaces::msg::Time &stamp) {
    const bool enabled{get_parameter("need_save").as_bool()};
    const auto directory{get_parameter("save_path").as_string()};
    const std::string prefix{std::to_string(stamp.sec) + "_" + std::to_string(stamp.nanosec)};
#ifndef DRONE_TRACKER_RK3576
    configureFrameSourceRecording(*mv_camera_, {enabled, directory, prefix});
#endif
    if (!recording_config_error_.empty()) {
        RCLCPP_ERROR(get_logger(), "Camera recording unavailable: %s", recording_config_error_.c_str());
        status_publisher_->publish(mavros_msgs::msg::StatusText::WARNING, 1,
            "Camera recording unavailable: " + recording_config_error_, true);
    }
    std::lock_guard<std::mutex> lock{bag_mutex_};
    if (!enabled) { return; }
    const auto path{std::filesystem::path{directory} / ("drone_rosbag_" + prefix)};
#ifdef DRONE_TRACKER_RK3576
    if (recording_manager_) {
        try {
            if (recording_hook_) { recording_hook_("before_session_open"); }
            recording_manager_->open(continuous_preview_ ? osd_round_.load() : round_number_.load() + 1,
                rclcpp::Clock{RCL_SYSTEM_TIME}.now().nanoseconds());
        }
        catch (const std::exception &error) {
            recording_manager_->cancelPendingStart();
            RCLCPP_ERROR(get_logger(), "Bag unavailable: %s; tracking continues", error.what());
            recording_failed_ = true;
        }
    }
#else
    if (std::filesystem::exists(path)) { throw std::runtime_error("Recording directory already exists: " + path.string()); }
    if (recording_hook_) { recording_hook_("open"); }
    rosbag_writer_ = std::make_unique<rosbag2_cpp::Writer>();
    rosbag_writer_->open(path.string());
    rosbag_writer_->create_topic({TOPIC_ODOM, "nav_msgs/msg/Odometry", rmw_get_serialization_format(), ""});
#endif
}

#ifdef DRONE_TRACKER_RK3576
void DroneTrackerNode::reportBagStatus(const BagSession::Status &status) {
            {
                std::lock_guard<std::mutex> lock{bag_status_mutex_};
                last_bag_status_ = status;
            }
            std::uint64_t accepted{}, written{}, dropped{};
            for (const auto &topic : status.topics) {
                accepted += topic.second.accepted;
                written += topic.second.written;
                dropped += topic.second.dropped;
                RCLCPP_INFO(get_logger(), "Bag topic=%s attempted=%lu accepted=%lu written=%lu dropped=%lu",
                    topic.first.c_str(), static_cast<unsigned long>(topic.second.attempted),
                    static_cast<unsigned long>(topic.second.accepted), static_cast<unsigned long>(topic.second.written),
                    static_cast<unsigned long>(topic.second.dropped));
            }
            RCLCPP_INFO(get_logger(), "Bag phase=%s accepted=%lu written=%lu dropped=%lu peak_bytes=%lu reason=%s",
                status.phase.c_str(), static_cast<unsigned long>(accepted), static_cast<unsigned long>(written),
                static_cast<unsigned long>(dropped), static_cast<unsigned long>(status.peak_bytes),
                status.reason.c_str());
            if (status.phase == "failed" || status.phase == "incomplete") {
                recording_failed_ = true;
                RCLCPP_ERROR(get_logger(), "Bag %s: %s; tracking continues", status.phase.c_str(), status.reason.c_str());
                status_publisher_->publish(mavros_msgs::msg::StatusText::WARNING, 1,
                    "Bag " + status.phase + ": " + status.reason, true);
            }
}
#endif

void DroneTrackerNode::sealRecording(const std::string &reason) noexcept {
#ifdef DRONE_TRACKER_RK3576
    std::lock_guard<std::mutex> lock{bag_mutex_};
    if (recording_manager_) { recording_manager_->seal(reason); }
#else
    (void)reason;
#endif
}

void DroneTrackerNode::closeRecording() noexcept {
#ifdef DRONE_TRACKER_RK3576
    if (recording_manager_) { recording_manager_->close(); }
#else
    std::lock_guard<std::mutex> lock{bag_mutex_};
    if (!rosbag_writer_) { return; }
    try {
        rosbag_writer_->close();
    } catch (const std::exception &error) {
        recording_failed_ = true;
        RCLCPP_ERROR(get_logger(), "Recording close failed: %s", error.what());
    }
    rosbag_writer_.reset();
#endif
}

void DroneTrackerNode::setupDisplay(std::unique_ptr<osd::DisplayBackend> backend) {
    osd::DisplayConfig config{};
    config.render_path = osd::parseRenderPath(get_parameter("osd.render_path").as_string());
    config.timing_enabled = get_parameter("osd.timing_enabled").as_bool();
    config.drm_device = get_parameter("osd.drm_device").as_string();
    config.connector = get_parameter("osd.connector").as_string();
    config.refresh_hz = get_parameter("osd.refresh_hz").as_double();
    config.craft_name = get_parameter("osd.craft_name").as_string();
    const auto width{get_parameter("osd.width").as_int()}, height{get_parameter("osd.height").as_int()};
    const auto stale{get_parameter("osd.frame_stale_ms").as_int()};
    const auto timeout{get_parameter("osd.telemetry_timeout_ms").as_int()};
    const auto cells{get_parameter("osd.battery_cells").as_int()};
    if (width < 2 || height < 2 || width > 4096 || height > 4096 || width % 2 || height % 2
        || !std::isfinite(config.refresh_hz) || config.refresh_hz < 1 || config.refresh_hz > 240
        || stale <= 0 || stale > 3600000 || timeout <= 0 || timeout > 3600000 || cells < 0 || cells > 32
        || config.drm_device.empty() || config.connector.empty() || config.craft_name.size() > 24
        || !std::all_of(config.craft_name.begin(), config.craft_name.end(),
                       [](unsigned char c) { return c >= 32 && c <= 126; })) {
        throw std::invalid_argument("Invalid osd.* startup configuration");
    }
    if (!get_parameter("osd.enabled").as_bool()) { return; }
    config.width = static_cast<int>(width); config.height = static_cast<int>(height);
    if (!backend) {
#ifdef DRONE_TRACKER_HAS_OSD
        backend = rk3576::createHdmiBackend(config);
#else
        throw std::invalid_argument("osd.enabled requires DRONE_TRACKER_BUILD_OSD=ON");
#endif
    }
    std::function<void(const osd::TimingWindow &)> timing_sink{};
    if (config.timing_enabled) {
        timing_sink = [this, path = config.render_path](const osd::TimingWindow &window) {
            const auto message{osd::formatTiming(window, path)};
            RCLCPP_INFO(get_logger(), "%s", message.c_str());
        };
    }
    osd_presenter_ = std::make_unique<osd::OsdPresenter>(std::move(backend), std::chrono::milliseconds{stale},
        osd::SteadyClock::now, std::move(timing_sink),
        [] { cpu_affinity::apply(cpu_affinity::Role::Display); },
        [this](const std::string &message) { RCLCPP_INFO(get_logger(), "%s", message.c_str()); },
        std::chrono::milliseconds{timeout});
    osd_presenter_->start();
    osd_telemetry_ = std::make_unique<osd::OsdTelemetryAdapter>(*this,
        [this](osd::TelemetrySnapshot snapshot) {
            osd_presenter_->updateTelemetry(std::move(snapshot));
            const auto failure{osd_presenter_->failure()};
            if (!failure.empty() && !osd_failure_reported_) {
                osd_failure_reported_ = true;
                osd_presenter_->reportTiming();
                RCLCPP_ERROR(get_logger(), "OSD disabled after display failure: %s; tracking continues", failure.c_str());
            }
            const auto now{osd::SteadyClock::now()};
            if (now - osd_last_report_ >= std::chrono::seconds{1}) {
                osd_last_report_ = now;
                osd_presenter_->reportTiming();
                const auto counts{osd_presenter_->counters()};
                RCLCPP_INFO(get_logger(), "OSD submitted=%lu replaced=%lu displayed=%lu commits=%lu rejected=%lu",
                    static_cast<unsigned long>(counts.submitted), static_cast<unsigned long>(counts.replaced),
                    static_cast<unsigned long>(counts.displayed), static_cast<unsigned long>(counts.refreshes),
                    static_cast<unsigned long>(counts.rejected));
                const auto calls{osd_submit_calls_.load()};
                if (calls > 0) {
                    RCLCPP_INFO(get_logger(), "OSD submit_calls=%lu submit_mean_us=%.3f submit_max_us=%.3f",
                        static_cast<unsigned long>(calls), osd_submit_ns_.load() / (1000.0 * calls),
                        osd_submit_max_ns_.load() / 1000.0);
                }
            }
        }, std::chrono::milliseconds{timeout}, static_cast<int>(cells),
        [this](bool active, osd::SteadyClock::time_point received) {
            osd_presenter_->missionReceived(active, received);
        },
        [this](osd::Measurement<osd::FlightState> flight) {
            osd_presenter_->flightReceived(std::move(flight));
        });
}

std::vector<std::pair<std::string, std::string>> DroneTrackerNode::intrinsicsMetadata() const {
    const auto number{[](double value) {
        std::ostringstream text{};
        text.imbue(std::locale::classic());
        text << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
        return text.str();
    }};
    return {{"camera.fx", number(cam_intrinsics_.fx)}, {"camera.fy", number(cam_intrinsics_.fy)},
        {"camera.cx", number(cam_intrinsics_.px)}, {"camera.cy", number(cam_intrinsics_.py)},
        {"intrinsics.fx_source", cam_intrinsics_.fx_supplied ? "supplied" : "calculated"},
        {"intrinsics.fy_source", cam_intrinsics_.fy_supplied ? "supplied" : "calculated"},
        {"intrinsics.delivered_width_px", std::to_string(cam_intrinsics_.width)},
        {"intrinsics.delivered_height_px", std::to_string(cam_intrinsics_.height)}};
}

void DroneTrackerNode::setup(PlatformFactory &factory)
{
    // Initialize publishers, subscribers, and services here
    this->get_parameter("visualized_result", enable_image_output_);
    this->get_parameter("use_history_timestamp", use_history_timestamp_);

#ifdef DRONE_TRACKER_RK3576
    for (const auto *name : {"use_sim_time", "use_history_timestamp"}) {
        if (get_parameter(name).as_bool()) { throw std::invalid_argument(std::string{name} + " must be false"); }
    }
#endif

    int width_px, height_px, output_width_px, output_height_px, fps;
    double pixel_size_um, focal_length_mm;
    bool flip, mirror;
    this->get_parameter("mv_camera.width_px", width_px);
    this->get_parameter("mv_camera.height_px", height_px);
    this->get_parameter("mv_camera.flip", flip);
    this->get_parameter("mv_camera.mirror", mirror);
    this->get_parameter("mv_camera.focal_length_mm", focal_length_mm);
    this->get_parameter("mv_camera.pixel_size_um", pixel_size_um);
    this->get_parameter("mv_camera.fps", fps);
    this->get_parameter("mv_camera.output_width_px", output_width_px);
    this->get_parameter("mv_camera.output_height_px", output_height_px);

    std::string video_source;
    this->get_parameter("video_source", video_source);
#ifdef DRONE_TRACKER_RK3576
    const bool shorthand{video_source.rfind("video", 0) == 0 && video_source.size() > 5
        && std::all_of(video_source.begin() + 5, video_source.end(), [](char c) { return c >= '0' && c <= '9'; })};
    const bool is_camera{get_parameter("execution.mode").as_string() != "Offline"
        && (shorthand || video_source.rfind("/dev/", 0) == 0)};
#else
    const bool is_camera = (video_source.substr(0, 5) == "video" && video_source.length() == 6);
#endif
#ifdef DRONE_TRACKER_RK3576
    camera_input_ = is_camera;
#endif

    const auto &overrides{get_node_parameters_interface()->get_parameter_overrides()};
    CameraIntrinsicsInput intrinsics_input{};
    if (overrides.count("camera.fx")) { intrinsics_input.fx = get_parameter("camera.fx").as_double(); }
    if (overrides.count("camera.fy")) { intrinsics_input.fy = get_parameter("camera.fy").as_double(); }
    intrinsics_input.focal_length_mm = focal_length_mm;
    intrinsics_input.pixel_size_um = pixel_size_um;
    intrinsics_input.reference_width = width_px;
    intrinsics_input.reference_height = height_px;
    if (!is_camera && (!intrinsics_input.fx || !intrinsics_input.fy)) {
        for (const char *name : {"mv_camera.focal_length_mm", "mv_camera.pixel_size_um",
                                "mv_camera.width_px", "mv_camera.height_px"}) {
            if (!overrides.count(name)) {
                throw std::invalid_argument(std::string{name}
                    + " must be explicitly supplied for the recording camera when deriving ROS video intrinsics");
            }
        }
    }
    const auto resolve_intrinsics{[&](int width, int height) {
        intrinsics_input.delivered_width = width;
        intrinsics_input.delivered_height = height;
        cam_intrinsics_ = resolveCameraIntrinsics(intrinsics_input);
    }};
#ifdef DRONE_TRACKER_RK3576
    // Native camera sources forbid resizing. Freeze owned recording metadata before constructing the source.
    if (is_camera) { resolve_intrinsics(width_px, height_px); }
#endif

    FrameSourceConfig source_config{};
    source_config.type = is_camera ? FrameSourceType::Camera : FrameSourceType::Video;
    auto &recording{source_config.camera_recording};
    recording.enabled = get_parameter("execution.mode").as_string() != "Offline"
        && get_parameter("recording.enabled").as_bool();
#ifndef DRONE_TRACKER_RK3576
    if (recording.enabled) { throw std::invalid_argument("Independent recording requires RK3576 SC233HGS"); }
#endif
    recording.directory = get_parameter("recording.directory").as_string();
    recording.bitrate_bps = get_parameter("recording.bitrate_bps").as_int();
    const auto segment{get_parameter("recording.segment_seconds").as_int()};
    const auto interval{get_parameter("recording.sync_interval_ms").as_int()};
    const auto maximum{get_parameter("recording.max_total_bytes").as_int()};
    const auto minimum{get_parameter("recording.min_free_bytes").as_int()};
    const bool invalid_recording{segment < 10 || segment > 600 || (interval != 500 && interval != 1000 && interval != 2000)
        || recording.bitrate_bps <= 0 || recording.bitrate_bps > INT32_MAX || maximum <= 0 || minimum <= 0};
    if (invalid_recording) {
#ifndef DRONE_TRACKER_RK3576
        throw std::invalid_argument("Invalid recording numeric startup parameter");
#else
        recording.preparation_error = "Invalid recording numeric startup parameter";
#endif
    }
    if (!invalid_recording) {
        recording.segment_seconds = static_cast<int>(segment); recording.sync_interval_ms = static_cast<int>(interval);
        recording.max_total_bytes = static_cast<std::uint64_t>(maximum);
        recording.min_free_bytes = static_cast<std::uint64_t>(minimum);
    }
#ifdef DRONE_TRACKER_RK3576
    source_config.path = shorthand ? "/dev/" + video_source : video_source;
    if (is_camera) {
        const auto mode{get_parameter("mv_camera.capture_mode").as_string()};
        if (mode != "continuous" && mode != "software_trigger") {
            throw std::invalid_argument("mv_camera.capture_mode requires continuous or software_trigger");
        }
        source_config.trigger_mode = mode == "software_trigger";
        const auto sensor_model{get_parameter("mv_camera.sensor_model").as_string()};
        if (sensor_model == "ar0234") {
            source_config.camera_sensor_model = CameraSensorModel::Ar0234;
        } else if (sensor_model == "sc233hgs") {
            source_config.camera_sensor_model = CameraSensorModel::Sc233hgs;
            if (source_config.trigger_mode) {
                throw std::invalid_argument(
                    "mv_camera.sensor_model=sc233hgs does not support software trigger; use continuous");
            }
        } else {
            throw std::invalid_argument(
                "mv_camera.sensor_model must be ar0234 or sc233hgs; requested: " + sensor_model);
        }
        source_config.camera_trigger_rate_hz = get_parameter("mv_camera.trigger_rate_hz").as_double();
        source_config.camera_media_device = get_parameter("mv_camera.media_device").as_string();
        source_config.camera_sensor_entity = get_parameter("mv_camera.sensor_entity").as_string();
        source_config.camera_buffer_count = static_cast<int>(get_parameter("mv_camera.buffer_count").as_int());
        const double rate{source_config.camera_trigger_rate_hz};
        if (source_config.camera_media_device.empty() || source_config.camera_sensor_entity.empty()
            || !std::isfinite(rate) || (source_config.trigger_mode ? rate < 1 || rate > fps : rate != 0)) {
            throw std::invalid_argument("Camera requires media_device, sensor_entity and mode-compatible trigger_rate_hz");
        }
    }
#else
    source_config.path = is_camera ? "/dev/" + video_source : video_source;
#endif
    source_config.width = width_px;
    source_config.height = height_px;
    source_config.fps = fps;
    source_config.output_width = output_width_px;
    source_config.output_height = output_height_px;
    source_config.flip = flip;
    source_config.mirror = mirror;
    source_config.use_history_timestamp = use_history_timestamp_;
#ifdef DRONE_TRACKER_RK3576
    if (recording.enabled) {
        if (!is_camera || source_config.camera_sensor_model != CameraSensorModel::Sc233hgs) {
            recording_config_error_ = "recording.enabled requires SC233HGS camera input";
            recording.enabled = false;
        }
        if (recording.enabled && recording.preparation_error.empty()) try {
            std::ostringstream identity{};
            identity << "program_sha256=" << recordingFileIdentity("/proc/self/exe") << '\n';
            auto names{list_parameters({}, 100).names};
            std::sort(names.begin(), names.end());
            for (const auto &name : names) {
                if (name == "camera.fx" || name == "camera.fy") { continue; }
                identity << name << '=' << get_parameter(name).value_to_string() << '\n';
            }
            for (const auto &entry : intrinsicsMetadata()) {
                identity << entry.first << '=' << entry.second << '\n';
            }
            const std::filesystem::path models{
                std::filesystem::path{ament_index_cpp::get_package_share_directory(ROS_PACKAGE_NAME)} / "models"};
            for (const char *name : {"tracker.yolo_engine", "tracker.nano_template_backbone",
                                     "tracker.nano_search_backbone", "tracker.nano_head"}) {
                std::filesystem::path path{get_parameter(name).as_string()};
                if (path.is_relative()) { path = models / path; }
                identity << name << " path=" << path.string()
                    << " sha256=" << recordingFileIdentity(path.string()) << '\n';
            }
            recording.identity = identity.str();
        } catch (const std::exception &error) {
            recording.preparation_error = error.what();
        }
    }
#endif
    RCLCPP_INFO(this->get_logger(), "Opening %s: %s", is_camera ? "camera device" : "video file", video_source.c_str());
    auto source{factory.createFrameSource(source_config)};
    if (!source) { throw std::runtime_error(source.error.describe()); }
    mv_camera_ = std::move(source.value);
    if (!mv_camera_->getImageSize(output_width_px, output_height_px)
        || output_width_px <= 0 || output_height_px <= 0) {
        throw std::invalid_argument("Input source image-size query failed or returned nonpositive dimensions");
    }
#ifdef DRONE_TRACKER_RK3576
    if (is_camera) {
        if (output_width_px != width_px || output_height_px != height_px) {
            throw std::invalid_argument("Native camera delivered dimensions differ from configured recording geometry");
        }
    } else {
        resolve_intrinsics(output_width_px, output_height_px);
    }
    publish_prediction_ = get_parameter("publish_prediction").as_bool();
    observation_builder_ = std::make_unique<TargetObservationBuilder>(cam_intrinsics_.fx, cam_intrinsics_.fy,
        cv::Point2d{cam_intrinsics_.px, cam_intrinsics_.py}, get_parameter("los.rate_filter_tau").as_double());
#else
    resolve_intrinsics(output_width_px, output_height_px);
#endif
    double fov_deg_w = std::atan2(output_width_px * 0.5, cam_intrinsics_.fx) * 180.0 / M_PI * 2.0;
    double fov_deg_h = std::atan2(output_height_px * 0.5, cam_intrinsics_.fy) * 180.0 / M_PI * 2.0;

    RCLCPP_INFO(this->get_logger(), "Camera Intrinsics: fx=%.17g (%s), fy=%.17g (%s), cx=%.17g, cy=%.17g",
        cam_intrinsics_.fx, cam_intrinsics_.fx_supplied ? "supplied" : "calculated",
        cam_intrinsics_.fy, cam_intrinsics_.fy_supplied ? "supplied" : "calculated",
        cam_intrinsics_.px, cam_intrinsics_.py);
    RCLCPP_INFO(this->get_logger(), "Camera FOV: horizontal=%.2f deg, vertical=%.2f deg", fov_deg_w, fov_deg_h);

    TrackerSettings tracker_settings;

    std::string share_dir = ament_index_cpp::get_package_share_directory(ROS_PACKAGE_NAME);
    std::cout << "Package share directory: " << share_dir << std::endl;

    this->get_parameter("tracker.yolo_engine", tracker_settings.yolo_engine_path);
    this->get_parameter("tracker.nano_backbone", tracker_settings.nanotrack_backbone_path);
    this->get_parameter("tracker.nano_head", tracker_settings.nanotrack_head_path);
    this->get_parameter("tracker.yolo_target_class_id", tracker_settings.target_class_id);
    this->get_parameter("tracker.yolo_conf_threshold", tracker_settings.yolo_conf_threshold);
    this->get_parameter("tracker.yolo_nms_threshold", tracker_settings.yolo_nms_threshold);
    this->get_parameter("tracker.yolo_interval", tracker_settings.yolo_interval);
    this->get_parameter("tracker.iou_reset_threshold", tracker_settings.iou_reset_threshold);
    this->get_parameter("tracker.iou_calibrate_threshold", tracker_settings.iou_calibrate_threshold);
    this->get_parameter("tracker.yolo_recall_relax_ratio", tracker_settings.yolo_recall_relax_ratio);
    this->get_parameter("tracker.max_position_jump", tracker_settings.max_position_jump);
    this->get_parameter("tracker.max_size_jump_ratio", tracker_settings.max_size_jump_ratio);
    this->get_parameter("tracker.max_box_area_ratio", tracker_settings.max_box_area_ratio);
    this->get_parameter("tracker.lost_max_count", tracker_settings.lost_max_count);
    this->get_parameter("tracker.tracking_roi_scale_factor", tracker_settings.roi_scale_factor);
    this->get_parameter("tracker.frame_buffer_size", tracker_settings.frame_buffer_size);
    this->get_parameter("tracker.jump_tolerance", tracker_settings.jump_tolerance);
    this->get_parameter("tracker.enable_dcf", tracker_settings.enable_dcf);
    this->get_parameter("tracker.dcf_fixed_template", tracker_settings.dcf.fixed_template);
    this->get_parameter("tracker.dcf_learning_rate", tracker_settings.dcf.learning_rate);
    this->get_parameter("tracker.dcf_lambda", tracker_settings.dcf.lambda_reg);
    this->get_parameter("tracker.dcf_psr_thresh", tracker_settings.dcf.psr_thresh);
    this->get_parameter("tracker.dcf_max_div_factor", tracker_settings.dcf_max_div_factor);
    this->get_parameter("tracker.kf_r_pos", tracker_settings.kf_r_pos);
    this->get_parameter("tracker.kf_r_size", tracker_settings.kf_r_size);
    this->get_parameter("tracker.kf_q_a", tracker_settings.kf_q_a);
    this->get_parameter("tracker.kf_q_size", tracker_settings.kf_q_size);

    // KF 内参来自相机参数（Python 端 camera.fov_deg 家族的等价物）
    tracker_settings.kf_fx = cam_intrinsics_.fx;
    tracker_settings.kf_fy = cam_intrinsics_.fy;
    tracker_settings.kf_cx0 = cam_intrinsics_.px;
    tracker_settings.kf_cy0 = cam_intrinsics_.py;

    auto resolve{[&share_dir](const std::string &value) {
        if (value.empty()) { return value; }
        const std::filesystem::path path{value};
        return path.is_absolute() ? path.string() : (std::filesystem::path{share_dir} / "models" / path).string();
    }};
    ModelPaths paths{tracker_settings.yolo_engine_path, tracker_settings.nanotrack_backbone_path,
        tracker_settings.nanotrack_head_path, get_parameter("tracker.nano_template_backbone").as_string(),
        get_parameter("tracker.nano_search_backbone").as_string()};
#ifdef DRONE_TRACKER_RK3576
    if (!paths.backbone.empty()) { throw std::invalid_argument("tracker.nano_backbone must be empty on RK3576"); }
    if (paths.template_backbone.empty()) { throw std::invalid_argument("tracker.nano_template_backbone is required"); }
    if (paths.search_backbone.empty()) { throw std::invalid_argument("tracker.nano_search_backbone is required"); }
#else
    if (!paths.template_backbone.empty() || !paths.search_backbone.empty()) {
        throw std::invalid_argument("Jetson requires shared tracker.nano_backbone, no split fields");
    }
    if (paths.backbone.empty()) { throw std::invalid_argument("tracker.nano_backbone is required"); }
#endif
    if (paths.yolo.empty()) { throw std::invalid_argument("tracker.yolo_engine is required"); }
    if (paths.head.empty()) { throw std::invalid_argument("tracker.nano_head is required"); }
    paths.yolo = resolve(paths.yolo);
    paths.backbone = resolve(paths.backbone);
    paths.head = resolve(paths.head);
    paths.template_backbone = resolve(paths.template_backbone);
    paths.search_backbone = resolve(paths.search_backbone);
    auto components{factory.createTrackerComponents(paths)};
    if (!components) { throw std::runtime_error(components.error.describe()); }
    tracker_ = HybridTracker::CreateInstance(tracker_settings, std::move(components.value));
    if (!tracker_->init())
    {
        throw std::runtime_error("Failed to initialize HybridTracker; check model contracts and target class");
    }

}

void DroneTrackerNode::setupRos() {
    gimbal_sub_ = this->create_subscription<sensor_msgs::msg::Imu>(
        TOPIC_GIMBAL,
#ifdef DRONE_TRACKER_RK3576
        rclcpp::QoS(rclcpp::KeepLast(10)).best_effort(),
#else
        rclcpp::QoS(rclcpp::KeepLast(1)).best_effort(),
#endif
        std::bind(&DroneTrackerNode::imu_callback, this, std::placeholders::_1)
    );

#ifndef DRONE_TRACKER_RK3576
    odom_sub_ = this->create_subscription<nav_msgs::msg::Odometry>(
        TOPIC_ODOM, 
        rclcpp::QoS(rclcpp::KeepLast(10)).best_effort(), 
        std::bind(&DroneTrackerNode::odom_callback, this, std::placeholders::_1));
#endif

    detection_pub_ = this->create_publisher<vision_msgs::msg::Detection2D>(
        TOPIC_TARGET_BBOX, 10);
#ifdef DRONE_TRACKER_RK3576
    los_pub_ = create_publisher<geometry_msgs::msg::TwistStamped>("/fpv/target_los", rclcpp::QoS{10}.reliable());
    image_pub_ = create_publisher<sensor_msgs::msg::Image>(TOPIC_TRACKER_IMAGE, rclcpp::QoS{1}.best_effort());
#else
    image_pub_ = create_publisher<sensor_msgs::msg::Image>(TOPIC_TRACKER_IMAGE, 10);
#endif
    tracker_state_pub_ = this->create_publisher<std_msgs::msg::Int8>(
        TOPIC_TRACKER_STATE, 10);

    status_publisher_ = std::make_unique<StatusPublisher>(*this, 2, observer_);
    
    trigger_sub_ = this->create_subscription<std_msgs::msg::Header>(
        TOPIC_TRACKER_TRIGGER, rclcpp::QoS(rclcpp::KeepLast(1)).best_effort(),
        [this](const std_msgs::msg::Header::SharedPtr msg)
        {
#ifdef DRONE_TRACKER_RK3576
            const auto receipt_ns{rclcpp::Clock{RCL_SYSTEM_TIME}.now().nanoseconds()};
            if (msg->frame_id == "OFF" && recording_manager_ && recording_hook_) {
                recording_hook_("off_received");
            }
            if (recording_manager_ && msg->frame_id != "ON" && msg->frame_id != "OFF") {
                recording_manager_->observeTrigger(*msg, receipt_ns);
            }
#endif
            RCLCPP_INFO(get_logger(), "Tracker trigger received frame_id=\"%s\" round=%lu",
                msg->frame_id.c_str(), static_cast<unsigned long>(osd_round_));
            if (osd_presenter_ && (msg->frame_id == "OFF" || msg->frame_id == "DISMISS")) {
                osd_presenter_->cancelMission(msg->frame_id == "DISMISS");
            }
            if (msg->frame_id == "ON") {
#ifdef DRONE_TRACKER_RK3576
                // Forward under the same control lock that selects the established round.
                runWithTrigger(msg->stamp, msg.get(), receipt_ns);
#else
                run(msg->stamp);
#endif
            } else if (msg->frame_id == "OFF") {
#ifdef DRONE_TRACKER_RK3576
                stopWithTrigger(msg.get(), receipt_ns);
#else
                stop();
#endif
            }
            if (observer_ && observer_->input) {
                observer_->input("/fpv/tracker_trigger", rclcpp::Time(msg->stamp).nanoseconds());
            }
        }
    );
#ifdef DRONE_TRACKER_RK3576
    if (get_parameter("execution.mode").as_string() != "Offline" && get_parameter("need_save").as_bool()) {
        try {
            if (!bag_config_error_.empty()) { throw std::invalid_argument(bag_config_error_); }
            recording_manager_ = std::make_unique<recording::RecordingManager>(*this, recording::readConfig(*this),
                recording_hook_, [this](const BagSession::Status &status) { reportBagStatus(status); });
        } catch (const std::exception &error) {
            RCLCPP_ERROR(get_logger(), "Bag configuration unavailable: %s; tracking continues", error.what());
            recording_failed_ = true;
        }
    }
#endif
}

void DroneTrackerNode::worker() {
    diagnostics::current_producer = diagnostics::Producer::Node;
    diagnostics::positionPoint(200);
    auto round{diagnostics::event(diagnostics::Type::RoundStart)};
    round.prediction_us = now().nanoseconds() / 1000; round.flags |= diagnostics::PredictionKnown;
    diagnostics::emit(round); round.type = diagnostics::Type::ClockRelation; diagnostics::emit(round);
    bool failed{};
    try {
        if (running) {
            if (!mv_camera_->start()) {
                const auto status{mv_camera_->status()};
                throw std::runtime_error("Input start failed [" + status.path + "]: " + status.reason);
            }
            run_state_ = RunState::Running;
            status_publisher_->publish(mavros_msgs::msg::StatusText::WARNING, 1, "Drone Tracker Started", true);
            processFrames();
        }
    } catch (const std::exception &error) {
        failed = true;
        if (observer_ && observer_->failure) { observer_->failure(error.what()); }
        RCLCPP_ERROR(get_logger(), "Round failed: %s", error.what());
        if (osd_presenter_) { osd_presenter_->endRound(osd_round_, osd::DisplayStatus::InputFailure); }
    }
    run_state_ = RunState::Stopping;
    running = false;
    sealRecording(failed ? "round_failure" : mv_camera_->status().state == FrameSourceState::Eof ? "eof" : "round_end");
    const auto stop_begin{std::chrono::steady_clock::now()};
    const bool source_stopped{mv_camera_->stop()};
    if (!source_stopped) { RCLCPP_ERROR(get_logger(), "Input cleanup failed: %s", mv_camera_->status().reason.c_str()); }
    tracker_->finishRound();
    reportAcquisition(true);
    if (camera_input_) {
        RCLCPP_INFO(get_logger(), "Round cleanup including model wait_us=%ld", static_cast<long>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - stop_begin).count()));
    }
    closeRecording();
    if (recording_failed_) { RCLCPP_ERROR(get_logger(), "Round ended: recording failure"); }
    if (osd_presenter_) {
        osd_presenter_->endRound(osd_round_, osd::DisplayStatus::Stopped);
    }
    status_publisher_->publish(mavros_msgs::msg::StatusText::WARNING, 1, "Drone Tracker Stopped", true);
    diagnostics::emit(diagnostics::event(diagnostics::Type::RoundEnd));
    run_state_ = RunState::Idle;
}

void DroneTrackerNode::reportAcquisition(bool final) {
#ifdef DRONE_TRACKER_RK3576
    if (!camera_input_) { return; }
    std::lock_guard<std::mutex> metrics{acquisition_mutex_};
    const auto now{std::chrono::steady_clock::now()};
    const auto state{mv_camera_->status()};
    const bool transition{state.camera.phase != last_camera_phase_
        || (state.recording.phase == "failed" && last_camera_recording_phase_ != "failed")};
    if (!final && !transition && now - last_acquisition_report_ < 1s) { return; }
    last_camera_phase_ = state.camera.phase;
    last_acquisition_report_ = now;
    const auto display{osd_presenter_ ? osd_presenter_->counters() : osd::PresentationCounters{}};
    RCLCPP_INFO(get_logger(),
        "Round performance round=%lu elapsed_mono_us=%ld consumed=%lu hdmi_displayed=%lu "
        "hdmi_replaced=%lu hdmi_rejected=%lu",
        static_cast<unsigned long>(round_number_), static_cast<long>(
            std::chrono::duration_cast<std::chrono::microseconds>(now - round_metrics_start_).count()),
        static_cast<unsigned long>(consumed_frames_.load()),
        static_cast<unsigned long>(display.displayed - round_display_start_.displayed),
        static_cast<unsigned long>(display.replaced - round_display_start_.replaced),
        static_cast<unsigned long>(display.rejected - round_display_start_.rejected));
    if (continuous_preview_) {
        std::uint64_t dispatched{}, replaced{}, source_sequence{}, round{}, window_dispatched{}, window_replaced{};
        FrameSourceStatus window_start{}, window_end{};
        {
            std::lock_guard<std::mutex> lock{control_mutex_};
            dispatched = dispatched_; replaced = tracking_replaced_;
            source_sequence = source_sequence_; round = osd_round_;
            window_start = round_source_start_;
            window_end = round_source_end_.value_or(state);
            const auto end_counts{round_dispatch_end_.value_or(std::make_pair(dispatched_, tracking_replaced_))};
            window_dispatched = end_counts.first - round_dispatched_start_;
            window_replaced = end_counts.second - round_replaced_start_;
        }
        RCLCPP_INFO(get_logger(), "Stream counters stream=%lu round=%lu source_sequence=%lu dispatched=%lu "
            "tracking_replaced=%lu preview_submitted=%lu paired_submitted=%lu window_read=%lu window_dequeued=%lu "
            "window_dispatched=%lu window_replaced=%lu",
            static_cast<unsigned long>(stream_id_), static_cast<unsigned long>(round),
            static_cast<unsigned long>(source_sequence), static_cast<unsigned long>(dispatched),
            static_cast<unsigned long>(replaced), static_cast<unsigned long>(preview_submitted_.load()),
            static_cast<unsigned long>(paired_submitted_.load()),
            static_cast<unsigned long>(window_end.read - window_start.read),
            static_cast<unsigned long>(window_end.camera.dequeued_total - window_start.camera.dequeued_total),
            static_cast<unsigned long>(window_dispatched), static_cast<unsigned long>(window_replaced));
    }
    const auto &recording{state.recording};
    if (recording.enabled) {
        const auto lag{recording.synced_known
            ? std::to_string(recording.latest_frame_us - recording.last_synced_frame_us) : "unknown"};
        RCLCPP_INFO(get_logger(),
            "Camera recording phase=%s round=%lu attempted=%lu accepted=%lu dropped=%lu cancelled=%lu "
            "encoded=%lu written=%lu synced=%lu lag_us=%s last_sync_mono_us=%ld sync_us=%ld "
            "used_bytes=%lu free_bytes=%lu prepare_us=%ld stop_us=%ld session=%s reason=%s",
            recording.phase.c_str(), static_cast<unsigned long>(recording.round),
            static_cast<unsigned long>(recording.attempted), static_cast<unsigned long>(recording.accepted),
            static_cast<unsigned long>(recording.dropped), static_cast<unsigned long>(recording.cancelled),
            static_cast<unsigned long>(recording.encoded), static_cast<unsigned long>(recording.written),
            static_cast<unsigned long>(recording.synced), lag.c_str(), static_cast<long>(recording.last_sync_monotonic_us),
            static_cast<long>(recording.sync_duration_us), static_cast<unsigned long>(recording.total_bytes),
            static_cast<unsigned long>(recording.free_bytes), static_cast<long>(recording.prepare_us),
            static_cast<long>(recording.stop_us), recording.session.c_str(), recording.reason.c_str());
        if (recording.phase == "failed" && last_camera_recording_phase_ != "failed") {
            status_publisher_->publish(mavros_msgs::msg::StatusText::WARNING, 1,
                "Camera recording failed: " + recording.reason, true);
        }
        last_camera_recording_phase_ = recording.phase;
    }
    RCLCPP_INFO(get_logger(),
        "Camera %s mode=%s requested_hz=%.3f actual_hz=%.3f commands=%lu command_errors=%lu skipped=%lu "
        "read=%lu enqueued=%lu queue_dropped=%lu sequence_gaps=%lu consumed=%lu time=%s "
        "unattributed_command_frame_difference=%ld clock_offset_delta_us=%ld stop_us=%ld restored=%d state=%d reason=%s",
        final ? "final" : "running", state.software_trigger ? "software_trigger" : "continuous",
        state.requested_trigger_hz, state.actual_trigger_hz, static_cast<unsigned long>(state.trigger_success),
        static_cast<unsigned long>(state.trigger_errors), static_cast<unsigned long>(state.trigger_skipped),
        static_cast<unsigned long>(state.read), static_cast<unsigned long>(state.enqueued),
        static_cast<unsigned long>(state.dropped), static_cast<unsigned long>(state.sequence_gaps),
        static_cast<unsigned long>(consumed_frames_.load()), state.time_source.c_str(),
        static_cast<long>(state.trigger_success) - static_cast<long>(state.read),
        static_cast<long>(state.clock_offset_delta_us), static_cast<long>(state.stop_us), state.controls_restored, static_cast<int>(state.state), state.reason.c_str());
    const auto &camera{state.camera};
    if (camera.phase != "disabled") {
        const std::string first{camera.first_frame_known
            ? std::to_string(camera.first_sequence) + ":" + std::to_string(camera.first_timestamp_us)
                + " latency_us=" + std::to_string(camera.first_latency_us)
            : "unknown"};
        RCLCPP_INFO(get_logger(),
            "Camera warmup phase=%s limits=2000000us/120frames/8consecutive elapsed_us=%ld "
            "dequeued_total=%lu examined=%u discarded=%lu repeats=%u streak=%u terminal_discarded=%lu "
            "first=%s reclaimed=%d reason=%s",
            camera.phase.c_str(), static_cast<long>(camera.warmup_us),
            static_cast<unsigned long>(camera.dequeued_total), camera.warmup_examined,
            static_cast<unsigned long>(camera.warmup_discarded), camera.warmup_repeats, camera.warmup_streak,
            static_cast<unsigned long>(camera.terminal_discarded), first.c_str(), camera.resources_reclaimed,
            camera.reason.c_str());
    }
#else
    (void)final;
#endif
}

void DroneTrackerNode::processFrames() {
    static const std::unordered_map<int, std::string> state_text_map = {
        {0, "Detecting..."},
        {1, "Target Found"},
        {2, "Tracking..."},
        {3, "Target Lost"}
    };

    cv::Mat frame;

    int count = 0;
    double avg_time_ms = 0.0;

    // Main processing loop
    while (rclcpp::ok() && running)
    {
        reportAcquisition(false);
        rclcpp::Time start_time = this->now();
        FrameRef frame_buffer;

#ifdef DRONE_TRACKER_RK3576
        constexpr auto frame_timeout{20ms};
#else
        constexpr auto frame_timeout{1s};
#endif
        std::uint64_t source_sequence{}, display_version{};
        if (continuous_preview_) {
            if (!takeTrackingFrame(frame_buffer, source_sequence, display_version)) { continue; }
        } else if (!waitForLatestFrame(*mv_camera_, frame_buffer, frame_timeout, [&] { start_time = this->now(); })) {
            const auto status{mv_camera_->status()};
            if (status.state == FrameSourceState::Running) { continue; }
            if (status.state == FrameSourceState::Failed) {
                throw std::runtime_error("Input failed [" + status.path + "] frame="
                    + std::to_string(status.frame_index) + ": " + status.reason);
            }
            // EOF 已在最后入队之后发布；再取一次避免超时和最后入队竞争。
            if (status.state != FrameSourceState::Eof || !mv_camera_->tryFrame(frame_buffer)) {
                RCLCPP_INFO(get_logger(), "Input ended: %s", status.state == FrameSourceState::Eof ? "EOF" : "stopped/unknown");
                if (osd_presenter_) {
                    osd_presenter_->endRound(osd_round_, status.state == FrameSourceState::Eof
                        ? osd::DisplayStatus::Eof : osd::DisplayStatus::InputFailure);
                }
                break;
            }
            FrameRef newer{};
            while (mv_camera_->tryFrame(newer)) {
                auto skipped{diagnostics::event(diagnostics::Type::FrameSkip, diagnostics::Reason::LatestSkip)};
                skipped.frame = frame_buffer->diagnosticIdentity(); skipped.frame_time_us = frame_buffer->timestampUs();
                skipped.flags |= diagnostics::FrameTimeKnown;
                diagnostics::emit(skipped); frame_buffer = std::move(newer);
            }
            auto selected{diagnostics::event(diagnostics::Type::FrameSelect)};
            selected.frame = frame_buffer->diagnosticIdentity(); selected.frame_time_us = frame_buffer->timestampUs();
            selected.flags |= diagnostics::FrameTimeKnown;
            diagnostics::emit(selected);
        }
        if (!running) {
            auto stopped{diagnostics::event(diagnostics::Type::PublishSkipped, diagnostics::Reason::Stopped)};
            if (frame_buffer) { stopped.frame = frame_buffer->diagnosticIdentity(); }
            diagnostics::emit(stopped); break;
        }

        // 构造帧上下文：帧时刻与当前时刻的相机旋转（无云台数据时保持单位阵）
        FrameContext ctx;
        ctx.frame = frame_buffer;
        const int64_t frame_timestamp_us = static_cast<int64_t>(frame_buffer->timestampUs());
        ctx.now_us = this->now().nanoseconds() / 1000;
#ifdef DRONE_TRACKER_RK3576
        bool observation_rotation_valid{}, pose_selected{};
        std::uint64_t pose_generation{};
#endif
        {
            std::lock_guard<std::mutex> lock(gimbal_mtx_);
            cv::Matx33d R;
            if (gimbal_history_.nearest(frame_timestamp_us, R)) { ctx.R_cam_at_frame = R; }
#ifdef DRONE_TRACKER_RK3576
            observation_rotation_valid = gimbal_history_.reference(frame_timestamp_us, ctx.now_us,
                publish_prediction_, ctx.now_us, ctx.R_cam_now, pose_selected);
            pose_generation = gimbal_history_.generation();
#else
            if (gimbal_history_.latest(R)) { ctx.R_cam_now = R; }
#endif
        }

        const auto sample_begin{diagnostics::measurement ? diagnostics::monotonicNs() : 0};
        const auto update_begin{update_timing_observer_ ? std::chrono::steady_clock::now()
            : std::chrono::steady_clock::time_point{}};
        TrackerOutput out = tracker_->update(ctx);
        if (continuous_preview_) {
            std::lock_guard<std::mutex> lock{control_mutex_};
            if (running && desired_on_ && display_version == display_version_ && startup_filter_
                && startup_collector_ && startup_collector_->snapshot().initialization_known) {
                startup_filter_ = false;
            }
        }
        if (diagnostics::measurement) {
            diagnostics::measureCall(sample_begin, diagnostics::monotonicNs() - sample_begin,
                frame_timestamp_us, out.consumed);
        }
        if (update_timing_observer_) {
            const auto update_end{std::chrono::steady_clock::now()};
            update_timing_observer_(
                std::chrono::duration_cast<std::chrono::microseconds>(update_begin.time_since_epoch()).count(),
                std::chrono::duration_cast<std::chrono::microseconds>(update_end - update_begin).count(), out.consumed);
        }

        if (!out.consumed) {
            auto skipped{diagnostics::event(diagnostics::Type::PublishSkipped, diagnostics::Reason::NotConsumed)};
            skipped.frame = frame_buffer->diagnosticIdentity(); skipped.prediction_us = ctx.now_us;
            diagnostics::emit(skipped);
        }
        auto elapsed = this->now() - start_time;
        double cost_ms = elapsed.seconds() * 1000;

        if (out.consumed)
        {
            std::unique_lock<std::mutex> publication{control_mutex_, std::defer_lock};
#ifdef DRONE_TRACKER_RK3576
            publication.lock();
            if (!running || (continuous_preview_ && (!desired_on_ || display_version != display_version_))) { continue; }
#else
            if (continuous_preview_) {
                publication.lock();
                if (!running || !desired_on_ || display_version != display_version_) { continue; }
            }
#endif
            ++consumed_frames_;
            if (osd_presenter_) {
                osd::PresentationPacket packet{frame_buffer, osd_round_, ++osd_sequence_,
                    frame_buffer->timestampUs(), static_cast<std::int8_t>(out.state), {}};
                if (continuous_preview_) {
                    packet.sequence = source_sequence;
                    packet.stream = stream_id_; packet.source_sequence = source_sequence;
                    packet.control_version = display_version; packet.kind = osd::PacketKind::Tracking;
                }
                const auto &box{out.display_box};
                if (box.is_valid && box.width > 0 && box.height > 0) {
                    const double left{std::max(0.0, box.cx - box.width / 2.0)};
                    const double top{std::max(0.0, box.cy - box.height / 2.0)};
                    const double right{std::min(static_cast<double>(frame_buffer->width()), box.cx + box.width / 2.0)};
                    const double bottom{std::min(static_cast<double>(frame_buffer->height()), box.cy + box.height / 2.0)};
                    if (right > left && bottom > top) {
                        packet.boxes.push_back({left, top, right - left, bottom - top, {}});
                    }
                }
                if (publication.owns_lock()) { publication.unlock(); }
                const auto submit_start{osd::SteadyClock::now()};
                if (osd_presenter_->submit(std::move(packet)) && continuous_preview_) { ++paired_submitted_; }
                const auto elapsed{static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    osd::SteadyClock::now() - submit_start).count())};
                // 只测完整 submit 调用（含旧包释放）；不把此耗时当作屏幕显示延迟。
                osd_submit_ns_.fetch_add(elapsed);
                if (elapsed > osd_submit_max_ns_.load()) { osd_submit_max_ns_.store(elapsed); }
                osd_submit_calls_.fetch_add(1);
#ifdef DRONE_TRACKER_RK3576
                publication.lock();
                if (!running || (continuous_preview_ && (!desired_on_ || display_version != display_version_))) { continue; }
#else
                if (continuous_preview_) {
                    publication.lock();
                    if (!running || !desired_on_ || display_version != display_version_) { continue; }
                }
#endif
            }
#ifdef DRONE_TRACKER_RK3576
            auto observation_event{diagnostics::event(diagnostics::Type::ObservationBbox)};
            observation_event.frame = frame_buffer->diagnosticIdentity();
            observation_event.frame_time_us = frame_timestamp_us;
            observation_event.prediction_us = ctx.now_us;
            observation_event.counts[0] = pose_selected ? 1 : (publish_prediction_ ? 2 : 0);
            observation_event.flags |= diagnostics::FrameTimeKnown | diagnostics::PredictionKnown;
            if (observation_generation_ != pose_generation) {
                observation_builder_->resetRates();
                observation_generation_ = pose_generation;
            }
            publishObservations(out.tracking ? &out.observation_box : nullptr, ctx.now_us * 1000,
                observation_rotation_valid ? &ctx.R_cam_now : nullptr, out.reset_los, observation_event, false);
#else
            // 发布实时预测框（KF predict_only(now) 外推），空 frame_id 表示无效检测。
            // 时间戳用外推时刻（与外推框同 epoch，避免下游对已外推的测量二次外推）
            auto detection_msg = std::make_shared<vision_msgs::msg::Detection2D>();
            detection_msg->header.stamp = rclcpp::Time(ctx.now_us * 1000);
            detection_msg->header.frame_id = out.tracking ? "camera_frame" : "";
            detection_msg->bbox.center.position.x = out.realtime_box.cx;
            detection_msg->bbox.center.position.y = out.realtime_box.cy;
            detection_msg->bbox.size_x = out.realtime_box.width;
            detection_msg->bbox.size_y = out.realtime_box.height;
            record(detection_msg, TOPIC_TARGET_BBOX, detection_msg->header.stamp);
            auto publication_event{diagnostics::event(diagnostics::Type::PublishStart)};
            publication_event.frame = frame_buffer->diagnosticIdentity(); publication_event.prediction_us = ctx.now_us;
            publication_event.frame_time_us = frame_buffer->timestampUs();
            publication_event.values[0] = this->now().nanoseconds();
            publication_event.flags |= diagnostics::PredictionKnown | diagnostics::FrameTimeKnown;
            diagnostics::observePublication(publication_event, [&] { detection_pub_->publish(*detection_msg); });
#endif

            // 状态仅变化时发布
            int8_t tracker_state_int = static_cast<int8_t>(out.state);
            if (tracker_state_int != last_tracker_state)
            {
                auto it = state_text_map.find(tracker_state_int);
                status_publisher_->publish(mavros_msgs::msg::StatusText::WARNING, 1,
                    it != state_text_map.end() ? it->second : "Unknown", true);
                auto msg = std::make_unique<std_msgs::msg::Int8>();
                msg->data = tracker_state_int;
                offline::publish(observer_, tracker_state_pub_, *msg);
                RCLCPP_INFO(get_logger(), "Tracker state published round=%lu value=%d",
                    static_cast<unsigned long>(osd_round_), static_cast<int>(tracker_state_int));
                last_tracker_state = tracker_state_int;
            }
        }

        if (enable_image_output_ && out.consumed)
        {
            const cv::Scalar color = cv::Scalar(
                (out.color & 0xFF), ((out.color >> 8) & 0xFF), ((out.color >> 16) & 0xFF));
            const int64_t frame_ts = static_cast<int64_t>(frame_buffer->timestampUs());

            bool frame_ready = false;
            {
                std::unique_ptr<FrameReadView> view = frame_buffer->mapRead();
                if (view)
                {
                    // 发布图像需要绘制检测框，因此无论原生格式如何都生成独立 BGR 副本。
                    // OpenCV 会按视图中的实际行跨度读取带填充的输入行。
                    if (view->pixelFormat() == FramePixelFormat::Gray8)
                    {
                        cv::cvtColor(view->mat(), frame, cv::COLOR_GRAY2BGR);
                        frame_ready = true;
                    }
                    else if (view->pixelFormat() == FramePixelFormat::Bgr8)
                    {
                        view->mat().copyTo(frame);
                        frame_ready = true;
                    }
                }
            }
            if (!frame_ready)
            {
                RCLCPP_ERROR(this->get_logger(), "Failed to map a supported frame for image publication");
            }
            else
            {
                if (out.display_box.is_valid)
                {
                    cv::Rect display_box = {
                        out.display_box.cx - out.display_box.width / 2,
                        out.display_box.cy - out.display_box.height / 2,
                        out.display_box.width,
                        out.display_box.height };
                    cv::rectangle(frame, display_box, color, 2, 1);
                }

                if (out.realtime_box.is_valid)
                {
                    // 红色实时预测框
                    cv::Point p1(out.realtime_box.cx - out.realtime_box.width / 2,
                                 out.realtime_box.cy - out.realtime_box.height / 2);
                    cv::Point p2(out.realtime_box.cx + out.realtime_box.width / 2,
                                 out.realtime_box.cy + out.realtime_box.height / 2);
                    cv::rectangle(frame, p1, p2, cv::Scalar(0, 0, 255), 2, 1);
                    cv::putText(frame, "Real-Time Pred", cv::Point(p1.x, std::max(20, p1.y - 10)),
                        cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(0, 0, 255), 2);
                }

                cv::putText(frame, "Cost: " + std::to_string(int(cost_ms)) + " ms",
                            cv::Point(20, 40), cv::FONT_HERSHEY_SIMPLEX, 1, color, 2);
                cv::putText(frame, out.info, cv::Point(20, 80), cv::FONT_HERSHEY_SIMPLEX, 1, color, 2);

                cv_bridge::CvImage cv_img;
                cv_img.header.stamp = rclcpp::Time(frame_ts*1000);
                cv_img.header.frame_id = "camera_frame";
                cv_img.encoding = "bgr8";
                cv_img.image = frame;
                auto img_msg = std::make_shared<sensor_msgs::msg::Image>();
                cv_img.toImageMsg(*img_msg);
                std::unique_lock<std::mutex> publication{control_mutex_, std::defer_lock};
#ifdef DRONE_TRACKER_RK3576
                publication.lock();
                if (!running || (continuous_preview_ && (!desired_on_ || display_version != display_version_))) { continue; }
#else
                if (continuous_preview_) {
                    publication.lock();
                    if (!running || !desired_on_ || display_version != display_version_) { continue; }
                }
#endif
#ifndef DRONE_TRACKER_RK3576
                record(img_msg, TOPIC_TRACKER_IMAGE, rclcpp::Time(frame_ts*1000),
                    sizeof(sensor_msgs::msg::Image) + img_msg->data.size());
#endif
                offline::publish(observer_, image_pub_, *img_msg);
            }

            elapsed = this->now() - start_time;
            cost_ms = elapsed.seconds() * 1000;
        }

        avg_time_ms = (avg_time_ms * count + cost_ms) / (count + 1);
        ++count;

        // 计算剩余时间以保持帧率
        int remaining_time_us = static_cast<int>((interval_ms_ - cost_ms) * 1000);
        if (remaining_time_us <= 0) remaining_time_us = 1000; // 至少等待1ms

        std::unique_lock<std::mutex> wait_lock{wait_mutex_};
        wait_cv_.wait_for(wait_lock, std::chrono::microseconds(remaining_time_us), [this] { return !running; });
    }

    std::cout << "Average tracking time per frame: " << std::fixed << std::setprecision(2) << avg_time_ms << " ms" << std::endl;

    if (!running && !recording_failed_) { RCLCPP_INFO(get_logger(), "Round ended: stop requested"); }
}

#ifdef DRONE_TRACKER_RK3576
void DroneTrackerNode::publishObservations(const cv::Rect2d *box, std::int64_t stamp_ns,
    const cv::Matx33d *rotation, bool reset_los, diagnostics::Event value, bool control) {
    auto bbox{std::make_shared<vision_msgs::msg::Detection2D>()};
    auto los{std::make_shared<geometry_msgs::msg::TwistStamped>()};
    auto emit{[control](diagnostics::Event event) {
        if (control) {
            if (auto *recorder = diagnostics::active.load(std::memory_order_acquire)) {
                recorder->submit(diagnostics::Producer::Control, event);
            }
        } else { diagnostics::emit(event); }
    }};
    if (!observation_builder_->build(box, stamp_ns, rotation, reset_los, *bbox, *los)) {
        value.type = diagnostics::Type::ObservationSuppressed;
        value.reason = diagnostics::Reason::RepeatedTime;
        emit(value);
        return;
    }
    const auto sequence{++observation_sequence_};
    value.values[0] = sequence;
    value.values[1] = static_cast<std::uint64_t>(stamp_ns);
    value.type = diagnostics::Type::ObservationBbox;
    if (!bbox->header.frame_id.empty()) { value.flags |= diagnostics::BoxValid; }
    diagnostics::setObservationValues(value, {bbox->bbox.center.position.x, bbox->bbox.center.position.y,
        bbox->bbox.size_x, bbox->bbox.size_y});
    emit(value);
    value.type = diagnostics::Type::ObservationLos;
    value.flags &= ~diagnostics::BoxValid;
    if (!los->header.frame_id.empty()) { value.flags |= diagnostics::BoxValid; }
    diagnostics::setObservationValues(value, {los->twist.linear.y, los->twist.linear.z,
        los->twist.angular.y, los->twist.angular.z});
    emit(value);
    {
        std::lock_guard<std::mutex> lock{bag_mutex_};
        if (recording_manager_) { recording_manager_->submitObservationPair(
            continuous_preview_ ? osd_round_.load() : round_number_.load(), bbox, los, control); }
    }
    // Each call has its own outcome. One failure must not erase the other call's evidence.
    auto publish{[&](bool is_los) {
        value.type = control ? (is_los ? diagnostics::Type::ControlLosStart : diagnostics::Type::ControlBboxStart)
            : (is_los ? diagnostics::Type::LosPublishStart : diagnostics::Type::PublishStart);
        value.flags &= ~(diagnostics::Complete | diagnostics::Critical);
        value.reason = diagnostics::Reason::None;
        value.values[6] = now().nanoseconds();
        emit(value);
        const auto start{diagnostics::monotonicNs()};
        try {
            if (is_los) { los_pub_->publish(*los); } else { detection_pub_->publish(*bbox); }
            value.flags |= diagnostics::Complete;
        } catch (const std::exception &error) {
            value.reason = diagnostics::Reason::PublishException;
            value.flags |= diagnostics::Critical;
            RCLCPP_ERROR(get_logger(), "Observation publication failed: %s", error.what());
        }
        value.type = control ? (is_los ? diagnostics::Type::ControlLosEnd : diagnostics::Type::ControlBboxEnd)
            : (is_los ? diagnostics::Type::LosPublishEnd : diagnostics::Type::PublishEnd);
        const auto end{diagnostics::monotonicNs()};
        value.duration_ns = end - start;
        value.values[6] = now().nanoseconds();
        emit(value);
        const bool success{(value.flags & diagnostics::Complete) != 0};
        auto captured{value};
        if (diagnostic_client_ && diagnostic_client_->region()) {
            captured.run_id = diagnostic_client_->region()->run_id;
            captured.round_id = diagnostic_client_->region()->round_id.load();
        }
        if (!control) {
            captured.update_id = diagnostics::current_update;
            captured.tracker_frame_id = diagnostics::current_tracker_frame;
            captured.request_id = diagnostics::current_request;
        }
        if (is_los) {
            offline::capture(observer_, *los, los_pub_->get_topic_name(), start, end, success, captured, control, stamp_ns);
        } else {
            offline::capture(observer_, *bbox, detection_pub_->get_topic_name(), start, end, success, captured, control, stamp_ns);
        }
    }};
    publish(false);
    publish(true);
}

void DroneTrackerNode::notifyObservationOff() {
    if (!observation_active_ || off_notified_) { return; }
    off_notified_ = true;
    observation_active_ = false;
    const auto stamp_us{std::max(now().nanoseconds() / 1000, observation_builder_->lastStamp() / 1000 + 1)};
    auto event{diagnostics::event(diagnostics::Type::ControlBboxStart)};
    event.flags |= diagnostics::ControlObservation;
    event.prediction_us = stamp_us;
    publishObservations(nullptr, stamp_us * 1000, nullptr, true, event, true);
}
#endif

#ifndef DRONE_TRACKER_RK3576
void DroneTrackerNode::odom_callback(const nav_msgs::msg::Odometry::SharedPtr msg)
{
    record(msg, TOPIC_ODOM, rclcpp::Time(msg->header.stamp));
}

#endif
void DroneTrackerNode::imu_callback(const sensor_msgs::msg::Imu::SharedPtr msg)
{
    // /fpv/gimbal 携带相机到世界的姿态（FLU 约定，由 apm_bridge 发布）。
    // 跟踪器 KF 只使用相对旋转 R_new^T * R_old，世界系约定无关紧要。
    // 无论是否 running 都持续积累，保证触发 ON 时历史已就绪。
    const auto& q = msg->orientation;
#ifdef DRONE_TRACKER_RK3576
    if (!std::isfinite(q.w) || !std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z)) { return; }
#endif
    if (q.w == 0.0 && q.x == 0.0 && q.y == 0.0 && q.z == 0.0) { return; }

    const int64_t ts_us = rclcpp::Time(msg->header.stamp).nanoseconds() / 1000;

    // 四元数 -> 旋转矩阵（与 Eigen toRotationMatrix 同式），归一化后按行列展开
    const double norm = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
#ifdef DRONE_TRACKER_RK3576
    if (!std::isfinite(norm) || norm <= 0) { return; }
#endif
    const double w = q.w / norm, x = q.x / norm, y = q.y / norm, z = q.z / norm;
    const cv::Matx33d R(
        1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - w * z), 2.0 * (x * z + w * y),
        2.0 * (x * y + w * z), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - w * x),
        2.0 * (x * z - w * y), 2.0 * (y * z + w * x), 1.0 - 2.0 * (x * x + y * y));

    {
        std::lock_guard<std::mutex> lock(gimbal_mtx_);
#ifdef DRONE_TRACKER_RK3576
        gimbal_history_.push(ts_us, R, true);
#else
        gimbal_history_.push(ts_us, R);
#endif
    }
    if (observer_ && observer_->input) { observer_->input(TOPIC_GIMBAL, ts_us * 1000); }
#ifndef DRONE_TRACKER_RK3576
    record(msg, TOPIC_GIMBAL, rclcpp::Time(msg->header.stamp));
#endif
}

StatusPublisher::StatusPublisher(rclcpp::Node &node, int hz, std::shared_ptr<offline::Observer> observer)
    : observer_{std::move(observer)}
{
    status_pub_ = node.create_publisher<mavros_msgs::msg::StatusText>(
        "/mavros/statustext/send", 10);
    status_timer_ = node.create_wall_timer(std::chrono::milliseconds(1000 / hz), [this](){
        static uint8_t severity;
        static std::string status;

        std::lock_guard<std::mutex> lock(status_mtx_);
        if (status_counter_<=0)
        {
            if (status_queue_.empty()) return;
            auto [level, counter, text] = status_queue_.front();
            severity = level;
            status = text;
            status_counter_ = counter;
            // printf("Publishing status: severity=%d, count=%d, text=%s\n", severity, status_counter_, status.c_str());
            status_queue_.pop();
        }
        if (status_counter_-- > 0)
        {
            // Publish status
            auto msg = std::make_unique<mavros_msgs::msg::StatusText>();
            msg->header.stamp = rclcpp::Clock().now();
            msg->severity = severity; // mavros_msgs::msg::StatusText::WARNING;
            msg->text= status;
            offline::publish(observer_, status_pub_, *msg);
        }
    });
}

StatusPublisher::~StatusPublisher()
{
    if (status_timer_)
        status_timer_->cancel();
}

bool StatusPublisher::publish(uint8_t severity, int count,const std::string& text, bool force)
{
    std::lock_guard<std::mutex> lock(status_mtx_);
    if (!force && (status_counter_ > 0 || !status_queue_.empty()))
        return false;
    status_queue_.emplace(severity, count, text);
    return true;
}
