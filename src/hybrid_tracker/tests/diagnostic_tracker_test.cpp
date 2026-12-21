#include "diagnostics/recorder.h"
#include "diagnostics/publication.h"
#include "diagnostic_test_access.h"
#include "yolo_detector.h"
#include "nano_tracker.h"
#include <filesystem>
#include <fstream>
#include <sys/wait.h>
#include <unistd.h>
#include "diagnostics/storage.h"
#include "platform/platform_factory.h"
#include "platform/frame_source_ops.h"
#include "platform/jetson/tracker_assembly.h"
#include "hybrid_tracker.h"
#include "model_test_support.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <future>
#include <iostream>
#include <mutex>
#include <type_traits>

bool HybridTrackerDiagnosticTestAccess::unreadResult(const YoloV8Detector &detector, YoloResult &result) {
    std::lock_guard<std::mutex> lock{detector.m_mutex};
    if (detector.m_executing || detector.m_new_request || !detector.m_result_ready) {
        return false;
    }
    result = detector.m_last_result;
    return true;
}

namespace {
using model_test::require;
static_assert(!std::is_copy_constructible_v<TrackerComponents>);
static_assert(std::is_nothrow_move_constructible_v<TrackerComponents>);
struct Trace {
    std::array<std::atomic<int>, 5> destroyed{};
    std::atomic<int> begins{};
    std::atomic<int> calls{};
    std::atomic<int> starts{};
    std::atomic<int> active{};
    std::atomic<int> unsafe_destroy{};
    std::atomic<int> templates{}, searches{}, fail_templates{}, fail_searches{}, search_delay_ms{};
    std::atomic<int> preprocess_error{}, template_error{static_cast<int>(model::ModelError::ExecutionFailure)};
    bool throw_template{};
    bool fail_yolo_prepare{}, throw_yolo_infer{};
    std::atomic<float> target_x{32.0f};
    std::atomic<float> target_score{0.9f};
    std::atomic<float> nano_shift{0.0f};
    std::vector<std::uint64_t> observed_source_times{};
    std::mutex mutex{};
    std::condition_variable cv{};
    bool block{};
    bool entered{};
    bool release{};
    bool block_template{};
    bool template_entered{};
    bool release_template{};
};
struct Lifetime {
    std::shared_ptr<Trace> trace;
    int slot;
    ~Lifetime() {
        ++trace->destroyed[slot];
        if (trace->active != 0) {
            ++trace->unsafe_destroy;
        }
    }
};
class View final : public FrameReadView {
public:
    explicit View(cv::Mat image) : image_{std::move(image)} {}
    int width() const noexcept override { return image_.cols; }
    int height() const noexcept override { return image_.rows; }
    FramePixelFormat pixelFormat() const noexcept override {
        return image_.channels() == 1 ? FramePixelFormat::Gray8 : FramePixelFormat::Bgr8;
    }
    std::size_t rowStrideBytes() const noexcept override { return image_.step; }
    const cv::Mat &mat() const noexcept override { return image_; }

private:
    cv::Mat image_;
};
// 不同模板实例是不同真实资源类型，无字符串标识或工厂实例令牌。
template <int Tag> class TestFrame final : public Frame {
public:
    TestFrame(const cv::Mat &image, std::uint64_t timestamp) : image_{image.clone()}, timestamp_{timestamp} {}
    int width() const noexcept override { return image_.cols; }
    int height() const noexcept override { return image_.rows; }
    FramePixelFormat pixelFormat() const noexcept override {
        return image_.channels() == 1 ? FramePixelFormat::Gray8 : FramePixelFormat::Bgr8;
    }
    std::uint64_t timestampUs() const noexcept override { return timestamp_; }
    diagnostics::FrameIdentity diagnosticIdentity() const noexcept override {
        return {timestamp_ / 10000, 1, static_cast<std::uint32_t>(timestamp_ / 10000 + 1000),
                diagnostics::CaptureKnown | diagnostics::DriverKnown};
    }
    std::unique_ptr<FrameReadView> mapRead() const override { return std::make_unique<View>(image_); }

private:
    cv::Mat image_;
    std::uint64_t timestamp_;
};
class Builder final : public FrameBuilder {
public:
    PlatformResult<FrameRef> copyFrom(const cv::Mat &image, std::uint64_t timestamp) override {
        if (image.empty() || (image.type() != CV_8UC1 && image.type() != CV_8UC3)) {
            return PlatformResult<FrameRef>::failure({"mock", "FrameBuilder", {}, "Unsupported image"});
        }
        return {std::make_shared<TestFrame<1>>(image, timestamp)};
    }
};
class Compatibility final : public FrameCompatibility {
public:
    explicit Compatibility(std::shared_ptr<Trace> trace) : lifetime_{std::move(trace), 4} {}
    PlatformDiagnostic validate(const FrameRef &frame) const override {
        if (!std::dynamic_pointer_cast<const TestFrame<1>>(frame)) {
            return {"mock", "FrameCompatibility", {}, "PlatformTypeMismatch"};
        }
        return {};
    }

private:
    Lifetime lifetime_;
};
class Input final : public PreparedModelInput {
public:
    explicit Input(ModelInputContract contract) : contract_{std::move(contract)} {}
    const ModelInputContract &contract() const noexcept override { return contract_; }

private:
    ModelInputContract contract_;
};
class Session final : public YoloFrameSession {
public:
    explicit Session(ModelInputContract contract, std::shared_ptr<Trace> trace)
        : contract_{std::move(contract)}, trace_{std::move(trace)} {}
    cv::Size sourceSize() const noexcept override { return {100, 80}; }
    PreprocessResult<YoloPreparedRegion> prepare(const cv::Rect &region) override {
        if (trace_->fail_yolo_prepare) {
            return PreprocessResult<YoloPreparedRegion>::failure(PreprocessError::EmptyFrame, "injected rejection");
        }
        const cv::Size size{region.empty() ? sourceSize() : region.size()};
        return {
            YoloPreparedRegion{std::make_shared<Input>(contract_), calculateLetterboxTransform(size, {64, 64}).value}};
    }

private:
    ModelInputContract contract_;
    std::shared_ptr<Trace> trace_;
};
class YoloPre final : public YoloPreprocessor {
public:
    explicit YoloPre(std::shared_ptr<Trace> trace) : lifetime_{std::move(trace), 1} {}
    PreprocessResult<std::unique_ptr<YoloFrameSession>> beginFrame(const FrameRef &frame,
                                                                   const ModelInputContract &c) override {
        ++lifetime_.trace->begins;
        {
            std::lock_guard<std::mutex> lock{lifetime_.trace->mutex};
            lifetime_.trace->observed_source_times.push_back(frame->timestampUs());
        }
        return {std::make_unique<Session>(c, lifetime_.trace)};
    }

private:
    Lifetime lifetime_;
};
class NanoPre final : public NanoTrackPreprocessor {
public:
    explicit NanoPre(std::shared_ptr<Trace> trace) : lifetime_{std::move(trace), 3} {}
    PreparedInputResult prepareTemplate(const FrameRef &, const cv::Point2f &, int,
                                        const ModelInputContract &c) override {
        if (lifetime_.trace->preprocess_error != 0) {
            return PreparedInputResult::failure(static_cast<PreprocessError>(lifetime_.trace->preprocess_error.load()),
                                                "template preparation injected");
        }
        return {std::make_shared<Input>(c)};
    }
    PreparedInputResult prepareSearch(const FrameRef &, const cv::Point2f &, int,
                                      const ModelInputContract &c) override {
        return {std::make_shared<Input>(c)};
    }
    void reset() noexcept override {}

private:
    Lifetime lifetime_;
};
class NumericStorage final : public model::TensorStorage {
public:
    explicit NumericStorage(std::vector<float> values) : values_{std::move(values)} {}
    const float *hostData() const noexcept override { return values_.data(); }
    std::size_t byteSize() const noexcept override { return values_.size() * sizeof(float); }

private:
    std::vector<float> values_{};
};
model::Tensor numericTensor(TensorShape shape, std::vector<float> values) {
    const auto bytes{values.size() * sizeof(float)};
    return {{std::move(shape), TensorElementType::Float32, TensorLayout::Linear, bytes, {}},
            std::make_shared<NumericStorage>(std::move(values))};
}
class Yolo final : public model::YoloBackend {
public:
    explicit Yolo(std::shared_ptr<Trace> trace) : lifetime_{std::move(trace), 0} {}
    model::Result<int> classCount() const override { return {1}; }
    ModelInputContract inputContract() const override {
        return {{1, 3, 64, 64}, TensorElementType::Float32, TensorLayout::Nchw, 1.0f / 255.0f};
    }
    model::Result<model::YoloPrediction> infer(const PreparedInputRef &) override {
        auto &t{*lifetime_.trace};
        ++t.calls;
        if (t.throw_yolo_infer) { throw std::runtime_error{"injected inference failure"}; }
        ++t.active;
        {
            std::unique_lock<std::mutex> lock{t.mutex};
            t.entered = true;
            t.cv.notify_all();
            require(t.cv.wait_for(lock, std::chrono::seconds{2}, [&t] { return !t.block || t.release; }),
                    "inference gate exceeded its deadline");
        }
        --t.active;
        std::vector<float> values(50, 0);
        values[0] = t.target_x.load();
        values[10] = 32;
        values[20] = 12.8f;
        values[30] = 12.8f;
        values[40] = t.target_score.load();
        return {{numericTensor({1, 5, 10}, std::move(values)), 1, 2}};
    }

private:
    Lifetime lifetime_;
};
class Nano final : public model::NanoTrackBackend {
public:
    explicit Nano(std::shared_ptr<Trace> trace) : lifetime_{std::move(trace), 2} {}
    model::Status setTemplate(const PreparedInputRef &) override {
        auto &trace{*lifetime_.trace};
        {
            std::unique_lock<std::mutex> lock{trace.mutex};
            trace.template_entered = true;
            trace.cv.notify_all();
            require(trace.cv.wait_for(lock, std::chrono::seconds{2}, [&] {
                return !trace.block_template || trace.release_template;
            }), "template gate exceeded its deadline");
        }
        const int count{++trace.templates};
        if (lifetime_.trace->throw_template) { throw std::runtime_error{"unknown numeric code"}; }
        if (count <= lifetime_.trace->fail_templates.load()) {
            return model::Status::failure(
                {static_cast<model::ModelError>(lifetime_.trace->template_error.load()), "mock", {}, {}, {}, "template injected"});
        }
        return {true};
    }
    model::Result<model::NanoPrediction> search(const PreparedInputRef &) override {
        std::this_thread::sleep_for(std::chrono::milliseconds{lifetime_.trace->search_delay_ms.load()});
        const int count{++lifetime_.trace->searches};
        if (count <= lifetime_.trace->fail_searches.load()) {
            return model::Result<model::NanoPrediction>::failure(
                {model::ModelError::ExecutionFailure, "mock", {}, {}, {}, "search injected"});
        }
        std::vector<float> location(900, 5.0f);
        const float shift{lifetime_.trace->nano_shift.load()};
        for (std::size_t index{}; index < 225; ++index) {
            location[index] += shift;
            location[450 + index] -= shift;
        }
        return {{model_test::tensor({1, 2, 15, 15}), numericTensor({1, 4, 15, 15}, std::move(location))}};
    }
    void reset() noexcept override {}

private:
    Lifetime lifetime_;
};
TrackerComponents components(const std::shared_ptr<Trace> &trace) {
    TrackerComponents result{};
    result.yolo = std::make_unique<Yolo>(trace);
    result.yolo_preprocessor = std::make_unique<YoloPre>(trace);
    result.nano = std::make_unique<Nano>(trace);
    result.nano_preprocessor = std::make_unique<NanoPre>(trace);
    result.compatibility = std::make_unique<Compatibility>(trace);
    return result;
}
DetectionThreadLauncher launcher(const std::shared_ptr<Trace> &trace, bool fail = false) {
    return [trace, fail](std::function<void()> work) {
        ++trace->starts;
        if (fail) {
            throw std::runtime_error("injected thread startup failure");
        }
        return std::thread{std::move(work)};
    };
}
TrackerSettings settings() {
    TrackerSettings result{};
    result.enable_dcf = false;
    return result;
}

std::vector<diagnostics::Event> captured(const diagnostics::SharedRegion &region) {
    std::vector<diagnostics::Event> values{};
    for (const auto &producer : region.producers) {
        const auto normal{producer.normal.write.load(std::memory_order_acquire)};
        const auto critical{producer.critical.write.load(std::memory_order_acquire)};
        for (std::uint64_t index{}; index < normal; ++index) {
            values.push_back(producer.normal.events[index % diagnostics::NORMAL_CAPACITY]);
        }
        for (std::uint64_t index{}; index < critical; ++index) {
            values.push_back(producer.critical.events[index % diagnostics::CRITICAL_CAPACITY]);
        }
    }
    return values;
}
bool hasEvent(const diagnostics::SharedRegion &region, diagnostics::Type type, diagnostics::Reason reason) {
    const auto events{captured(region)};
    return std::any_of(events.begin(), events.end(),
                       [=](const auto &event) { return event.type == type && event.reason == reason; });
}
FrameContext context(std::uint64_t id) {
    FrameContext value{};
    value.frame = std::make_shared<TestFrame<1>>(cv::Mat{80, 100, CV_8UC1, cv::Scalar{42}}, id * 10000);
    value.now_us = id * 10000 + 100;
    return value;
}
void waitModel(const std::shared_ptr<Trace> &trace, int count) {
    const auto end{std::chrono::steady_clock::now() + std::chrono::seconds{2}};
    while (trace->calls.load() < count && std::chrono::steady_clock::now() < end) {
        std::this_thread::yield();
    }
    require(trace->calls.load() >= count, "模型未进入受控调用");
}
struct Recording {
    std::unique_ptr<diagnostics::SharedRegion> region{std::make_unique<diagnostics::SharedRegion>()};
    diagnostics::Recorder recorder;
    explicit Recording(diagnostics::Mode mode) : recorder{*region, -1, mode} {
        region->run_id = 99;
        diagnostics::current_update = diagnostics::current_tracker_frame = diagnostics::current_request = 0;
        diagnostics::current_producer = diagnostics::Producer::Node;
        diagnostics::active.store(mode == diagnostics::Mode::Off ? nullptr : &recorder);
    }
    ~Recording() { diagnostics::active.store(nullptr); }
};
const char *inspector{};
void waitIdle(const HybridTracker &tracker) {
    const auto deadline{std::chrono::steady_clock::now() + std::chrono::seconds{2}};
    while (!HybridTrackerDiagnosticTestAccess::idle(tracker) && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    require(HybridTrackerDiagnosticTestAccess::idle(tracker), "受控检测未在截止内完成");
}
void report(const diagnostics::SharedRegion &region, const std::string &name, const std::string &expected) {
    const auto directory{std::filesystem::temp_directory_path() /
                         ("diagnostic-algorithm-" + name + std::to_string(::getpid()))};
    std::filesystem::remove_all(directory);
    diagnostics::StorageConfig config{};
    config.directory = directory / "raw";
    config.minimum_free_bytes = 0;
    auto metadata{std::make_unique<diagnostics::SharedRegion>()};
    metadata->run_id = region.run_id;
    diagnostics::Storage storage{config, *metadata};
    require(storage.open(), "报告日志创建失败");
    const auto values{captured(region)};
    require(storage.append(values.data(), values.size()) && storage.finish(true), "真实事件保存失败");
    const auto raw{storage.path().string()}, output{(directory / "export").string()};
    const pid_t child{::fork()};
    if (child == 0) {
        ::execl(inspector, inspector, raw.c_str(), "--output", output.c_str(), nullptr);
        ::_exit(127);
    }
    int status{};
    ::waitpid(child, &status, 0);
    require(WIFEXITED(status) && WEXITSTATUS(status) == 0, "检查器失败");
    std::ifstream input{directory / "export/timeline.txt"};
    const std::string timeline{std::istreambuf_iterator<char>{input}, {}};
    require(timeline.find(expected) != std::string::npos, "中文报告与注入事实不一致");
    std::filesystem::remove_all(directory);
}
void testActualInferenceObservation() {
    for (int failure{0}; failure < 3; ++failure) {
        Recording recording{diagnostics::Mode::Basic};
        auto trace{std::make_shared<Trace>()};
        trace->fail_yolo_prepare = failure == 1;
        trace->throw_yolo_infer = failure == 2;
        YoloV8Detector detector{std::make_unique<Yolo>(trace), std::make_unique<YoloPre>(trace),
            0.5f, 0.45f, 0, 1.0f};
        require(detector.init(), "inference observation detector init");
        require(detector.request(context(1).frame, 1), "inference observation request");
        YoloResult result{};
        const auto deadline{std::chrono::steady_clock::now() + std::chrono::seconds{2}};
        bool read{};
        while (!(read = detector.get_result(result)) && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::yield();
        }
        detector.stop();
        require(read, "inference observation result timeout");
        int observed{}, stages{};
        for (const auto &value : captured(*recording.region)) {
            if (value.type == diagnostics::Type::DetectStage) {
                ++stages;
                observed += (value.flags & diagnostics::Observed) != 0;
            }
        }
        require(stages > 0 && observed == trace->calls.load(), "stage count is not actual inference count");
        require(failure == 1 ? observed == 0 : observed > 0, "inference attempted marker incorrect");
    }
}
void testHistoryMissAndPartialCatchup() {
    for (auto mode : {diagnostics::Mode::Off, diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        for (bool evicted : {false, true}) {
            Recording recording{mode};
            auto trace{std::make_shared<Trace>()};
            trace->block = true;
            trace->fail_searches = 2;
            auto config{settings()};
            config.frame_buffer_size = evicted ? 3 : 30;
            auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
            require(tracker->init(), "tracker init");
            tracker->update(context(1));
            waitModel(trace, 1);
            for (unsigned frame{2}; frame <= 25; ++frame) {
                tracker->update(context(frame));
            }
            {
                std::lock_guard<std::mutex> lock{trace->mutex};
                trace->release = true;
            }
            trace->cv.notify_all();
            const auto end{std::chrono::steady_clock::now() + std::chrono::seconds{2}};
            while (!hasEvent(*recording.region, diagnostics::Type::DetectEnd, diagnostics::Reason::None) &&
                   std::chrono::steady_clock::now() < end) {
                std::this_thread::yield();
            }
            waitIdle(*tracker);
            YoloResult old{};
            old.frame_id = 1; old.source.width = 100; old.source.height = 80;
            old.source.capture_time_us = 10000; old.has_target = true;
            old.best.box = {40, 30, 20, 20};
            HybridTrackerDiagnosticTestAccess::result(*tracker, old);
            tracker->update(context(26));
            tracker->finishRound();
            tracker.reset();
            const auto events{captured(*recording.region)};
            if (mode == diagnostics::Mode::Off) { continue; }
            if (evicted) {
                require(hasEvent(*recording.region, diagnostics::Type::HistoryLookup, diagnostics::Reason::HistoryMiss),
                        "来源淘汰未记录真实 miss");
                report(*recording.region, "history", "不能推断为检测无目标或初始化失败");
            } else {
                bool partial{};
                std::uint32_t step_count{}, failed_steps{};
                for (const auto &event : events) {
                    if (event.type == diagnostics::Type::CatchupStep) {
                        require(event.frame.capture_id >= 2 && event.frame.capture_id <= 26,
                                "补跟踪记录未关联真实历史帧");
                        require(event.frame_time_us == event.frame.capture_id * 10000
                                    && (event.flags & diagnostics::FrameTimeKnown),
                                "补跟踪帧时间数值或已知有效位不符");
                        ++step_count;
                        if (!(event.flags & diagnostics::Complete)) { ++failed_steps; }
                    }
                    if (event.type == diagnostics::Type::CatchupEnd && event.counts[2] == 2 && event.counts[0] > 2 &&
                        (event.flags & diagnostics::Complete)) {
                        partial = true;
                    }
                }
                require(step_count > 2 && failed_steps == 2, "未同时验证成功与失败补跟踪步骤的时间");
                require(partial, "部分补帧失败改变继续规则或未记录汇总");
                report(*recording.region, "partial", "失败 2；整体恢复成功");
            }
        }
}
}

void testInitFailureAndLowIou() {
    Recording recording{diagnostics::Mode::Basic};
    auto trace{std::make_shared<Trace>()};
    trace->fail_templates = 1;
    auto config{settings()};
    config.yolo_interval = 1;
    config.iou_reset_threshold = 1.1f;
    config.iou_calibrate_threshold = 1.2f;
    config.max_position_jump = 10000;
    config.max_size_jump_ratio = 10000;
    config.lost_max_count = 5;
    auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
    require(tracker->init(), "tracker init");
    std::vector<AlgorithmSource> initialized{};
    tracker->setSourceObserver([&](bool initialization, const AlgorithmSource &source) {
        if (initialization) { initialized.push_back(source); }
    });
    for (unsigned frame{1}; frame <= 25; ++frame) {
        tracker->update(context(frame));
        waitIdle(*tracker);
    }
    tracker->finishRound();
    tracker.reset();
    require(hasEvent(*recording.region, diagnostics::Type::InitializeEnd, diagnostics::Reason::InitFailed),
            "单次初始化失败未记录");
    bool fifth{};
    for (const auto &event : captured(*recording.region)) {
        if (event.type == diagnostics::Type::Decision && event.reason == diagnostics::Reason::LowIou &&
            event.counts[0] == 4 && event.counts[1] == 5 && (event.flags & diagnostics::Critical)) {
            fifth = true;
        }
    }
    require(fifth, "第五次低 IoU 被误记无目标或未记录清框");
    const auto events{captured(*recording.region)};
    const auto successful{std::count_if(events.begin(), events.end(), [](const auto &e) {
        return e.type == diagnostics::Type::InitializeEnd && (e.flags & diagnostics::Complete);
    })};
    require(initialized.size() == static_cast<std::size_t>(successful) && !initialized.empty(),
        "Initialization hook reported failed initialization or lost a successful source");
    for (const auto &source : initialized) {
        require(source.timestamp_us == source.frame_id * 10000 && source.request_id,
            "Initialization source lost historical image or detector request identity");
    }
    report(*recording.region, "iou", "低IoU");
}
void testInitializationErrorCodes() {
    for (unsigned scenario{}; scenario < 5; ++scenario) {
        Recording recording{diagnostics::Mode::Basic};
        auto trace{std::make_shared<Trace>()};
        if (scenario < 2) {
            trace->preprocess_error = static_cast<int>(scenario == 0
                ? PreprocessError::InputBusy : PreprocessError::PlatformFailure);
        } else if (scenario < 4) {
            trace->fail_templates = 1;
            trace->template_error = static_cast<int>(scenario == 2
                ? model::ModelError::ContractMismatch : model::ModelError::ExecutionFailure);
        } else { trace->throw_template = true; }
        NanoTracker tracker{std::make_unique<Nano>(trace), std::make_unique<NanoPre>(trace)};
        tracker.init(context(1).frame, {40, 30, 20, 20});
        require(!tracker.isInitialized(), "错误注入未失败");
        const auto events{captured(*recording.region)};
        const auto failure{std::find_if(events.begin(), events.end(), [](const auto &value) {
            return value.type == diagnostics::Type::InitializeEnd && value.reason == diagnostics::Reason::InitFailed;
        })};
        require(failure != events.end(), "缺少初始化底层错误");
        require(((failure->flags & diagnostics::ErrorCodeKnown) != 0) == (scenario < 4), "错误有效性伪造");
        if (scenario < 4) {
            require(failure->values[1] == (scenario < 2 ? 1U : 2U) &&
                    failure->values[2] == static_cast<unsigned>(scenario < 2
                        ? trace->preprocess_error.load() : trace->template_error.load()),
                    "真实错误域或码丢失");
        }
        report(*recording.region, "error" + std::to_string(scenario), scenario == 4 ? "数值错误未知" :
               (scenario < 2 ? "数值错误域=预处理，码=" : "数值错误域=模型，码="));
    }
}
void testNanoFailureWithHighIou() {
    Recording recording{diagnostics::Mode::Basic};
    auto trace{std::make_shared<Trace>()};
    auto config{settings()};
    config.yolo_interval = 1;
    config.iou_reset_threshold = 0.1f;
    config.roi_scale_factor = 100;
    config.max_position_jump = config.max_size_jump_ratio = 10000;
    auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
    require(tracker->init(), "tracker init");
    for (unsigned id{1}; id <= 3; ++id) { tracker->update(context(id)); waitIdle(*tracker); }
    trace->fail_searches = trace->searches.load() + 1;
    tracker->update(context(4)); waitIdle(*tracker);
    const auto events{captured(*recording.region)};
    require(std::any_of(events.begin(), events.end(), [](const auto &value) {
        return value.type == diagnostics::Type::Decision && value.reason == diagnostics::Reason::NanoUpdateFailed
            && value.iou >= value.threshold && value.values[2] == 0;
    }), "高IoU但Nano失败被误记低IoU");
    tracker->finishRound(); tracker.reset();
    report(*recording.region, "high-iou", "跟踪更新失败");
}
void testActualJumpCounters() {
    for (const bool enable_dcf : {false, true}) {
        Recording recording{diagnostics::Mode::Basic};
        auto trace{std::make_shared<Trace>()};
        auto config{settings()};
        config.enable_dcf = enable_dcf;
        config.yolo_interval = 100;
        config.jump_tolerance = 3;
        auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
        require(tracker->init(), "tracker init");
        tracker->update(context(1)); waitIdle(*tracker);
        tracker->update(context(2)); waitIdle(*tracker);
        HybridTrackerDiagnosticTestAccess::jump(*tracker, 0, -1, -1);
        tracker->update(context(3)); tracker->update(context(4));
        HybridTrackerDiagnosticTestAccess::jump(*tracker, 2, 10000, 10000);
        tracker->update(context(5));
        HybridTrackerDiagnosticTestAccess::jump(*tracker, 5, -1, -1);
        const auto persistent{tracker->update(context(6))};
        require(!persistent.consumed && !persistent.tracking
                    && !persistent.display_box.is_valid && !persistent.prediction_box.is_valid
                    && persistent.state == TrackerState::Tracking,
                "native jump changed its early-return output or invented TargetLost");
        bool first{}, second{}, recovered{}, reset{}, basis{};
        for (const auto &value : captured(*recording.region)) {
            if (value.type == diagnostics::Type::JumpComparison && value.values[0] == 1 &&
                (value.flags & diagnostics::OtherBoxValid)) { basis = true; }
            if (value.type != diagnostics::Type::Decision || !(value.flags & diagnostics::NanoCounter)) { continue; }
            first |= value.reason == diagnostics::Reason::NanoJump
                     && value.counts[0] == 0 && value.counts[1] == 1 && value.counts[2] == 1;
            second |= value.reason == diagnostics::Reason::NanoJump
                      && value.counts[0] == 1 && value.counts[1] == 2 && value.counts[2] == 2;
            recovered |= value.reason == diagnostics::Reason::None && value.counts[0] == 2 && value.counts[2] == 0;
            reset |= value.reason == diagnostics::Reason::NanoJump
                     && value.counts[0] == 5 && value.counts[1] == 6 && value.counts[2] == 0
                     && (value.flags & diagnostics::Critical)
                     && (value.flags & diagnostics::OtherBoxValid) && value.other_box[2] > 0;
        }
        require(first && second && recovered && reset && basis, "跳变未达门槛、归零或实际计数/比较框缺失");
        tracker->finishRound(); tracker.reset();
        report(*recording.region, "jump-counters", "实际计数 [5 6 0 3");
    }
}
std::vector<std::pair<TrackerOutput, std::pair<float, std::uint64_t>>> runMode(diagnostics::Mode mode,
                                                                               std::array<int, 3> &calls) {
    Recording recording{mode};
    auto trace{std::make_shared<Trace>()};
    auto config{settings()};
    config.yolo_interval = 1;
    config.max_position_jump = 10000;
    config.max_size_jump_ratio = 10000;
    auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
    require(tracker->init(), "mode init");
    std::vector<std::pair<TrackerOutput, std::pair<float, std::uint64_t>>> outputs{};
    auto frame{context(1)};
    auto view{frame.frame->mapRead()};
    const auto hash{[](const cv::Mat &image) {
        std::uint64_t value{1469598103934665603ULL};
        for (int row{}; row < image.rows; ++row) {
            for (int column{}; column < image.cols * image.channels(); ++column) {
                value = (value ^ image.ptr<unsigned char>(row)[column]) * 1099511628211ULL;
            }
        }
        return value;
    }};
    const auto before{hash(view->mat())};
    outputs.push_back({tracker->update(frame), {tracker->lastNanoScore(), static_cast<std::uint64_t>(frame.now_us)}});
    waitIdle(*tracker);
    for (unsigned index{2}; index <= 8; ++index) {
        auto input{context(index)};
        outputs.push_back(
            {tracker->update(input), {tracker->lastNanoScore(), static_cast<std::uint64_t>(input.now_us)}});
        waitIdle(*tracker);
    }
    outputs.push_back({tracker->update(context(8)),
                       {tracker->lastNanoScore(),
                        static_cast<std::uint64_t>(context(8).now_us)}}); // repeated time suppresses only the observation.
    require(outputs.back().first.consumed, "重复时间未保持图像与状态路径");
    require(hash(view->mat()) == before, "图像内容变化");
    tracker->finishRound();
    tracker.reset();
    calls = {trace->calls.load(), trace->templates.load(), trace->searches.load()};
    require(frame.frame.use_count() == 1, "诊断保留额外帧引用");
    if (mode == diagnostics::Mode::Detail) {
        require(hasEvent(*recording.region, diagnostics::Type::Timing, diagnostics::Reason::None), "detail 未记录阶段");
    }
    return outputs;
}
void testHistoricalArbitrationAndWatchdog() {
    for (auto mode : {diagnostics::Mode::Off, diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        Recording recording{mode};
        auto trace{std::make_shared<Trace>()};
        auto config{settings()}; config.frame_buffer_size = 2;
        auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
        require(tracker->init(), "arbitration init");
        unsigned frame{1};
        auto prepare = [&](int lost = 4, int watchdog = 60) {
            HybridTrackerDiagnosticTestAccess::prime(*tracker, context(frame).frame, lost, watchdog);
            HybridTrackerDiagnosticTestAccess::skipSubmission(*tracker);
        };
        auto reply = [&](bool tracker_valid, bool prediction_valid, cv::Rect2f box, bool target = true) {
            YoloResult value{}; value.frame_id = 744; value.has_target = target;
            value.best.box = box; value.source.frame_id = 744; value.source.width = 100; value.source.height = 80;
            value.source.capture_time_us = 10000;
            value.source.tracker_box = {0, 0, 20, 20}; value.source.prediction_box = {0, 0, 20, 20};
            value.source.tracker_valid = tracker_valid; value.source.prediction_valid = prediction_valid;
            HybridTrackerDiagnosticTestAccess::result(*tracker, value);
            return tracker->update(context(++frame));
        };
        prepare();
        YoloResult previous_round{}; previous_round.frame_id = 1;
        previous_round.has_target = false; previous_round.source.generation = 999;
        HybridTrackerDiagnosticTestAccess::result(*tracker, previous_round);
        tracker->update(context(++frame));
        require(HybridTrackerDiagnosticTestAccess::counters(*tracker)[0] == 4,
                "previous round result changed current frame with repeated identity");
        for (bool prediction : {false, true}) {
            prepare(); reply(false, prediction, {0, 0, 20, 20});
            auto counts{HybridTrackerDiagnosticTestAccess::counters(*tracker)};
            require(counts[0] == 4 && counts[1] == 0 && counts[2], "missing context changed evidence or watchdog");
        }
        for (bool prediction : {false, true}) {
            prepare(); reply(true, prediction, {4, 0, 20, 20});
            auto counts{HybridTrackerDiagnosticTestAccess::counters(*tracker)};
            require(counts[0] == 0 && counts[1] == 0 && counts[2], "metadata-only historical overlap not accepted");
        }
        prepare(0); reply(true, false, {70, 50, 20, 20});
        require(HybridTrackerDiagnosticTestAccess::counters(*tracker)[0] == 1, "genuine low overlap became neutral");
        prepare(0);
        HybridTrackerDiagnosticTestAccess::jump(*tracker, 0, 5, 10000);
        const auto templates_before{trace->templates.load()};
        for (int index{1}; index <= 3; ++index) {
            HybridTrackerDiagnosticTestAccess::skipSubmission(*tracker);
            reply(true, false, {70, 50, 20, 20});
            require(HybridTrackerDiagnosticTestAccess::counters(*tracker)[0] == index,
                    "unavailable jump recovery falsely confirmed tracking");
        }
        require(trace->templates == templates_before, "missing pixels attempted initialization");
        prepare(0);
        for (int index{0}; index < 5; ++index) {
            HybridTrackerDiagnosticTestAccess::skipSubmission(*tracker);
            const auto output{reply(false, false, {}, false)};
            if (index == 4) { require(output.state == TrackerState::TargetLost, "fifth no-target did not lose target"); }
        }
        prepare(0, 0);
        for (int index{1}; index <= 61; ++index) {
            HybridTrackerDiagnosticTestAccess::skipSubmission(*tracker);
            const auto output{tracker->update(context(++frame))};
            const auto counts{HybridTrackerDiagnosticTestAccess::counters(*tracker)};
            if (index == 60) { require(counts[1] == 60 && counts[2], "watchdog fired at sixty"); }
            if (index == 61) {
                require(counts[1] == 0 && !counts[2], "watchdog did not fire at sixty-one");
                require(output.consumed && !output.tracking && output.state == TrackerState::Tracking
                            && !output.display_box.is_valid && !output.prediction_box.is_valid,
                        "watchdog changed its timeout output or invented TargetLost");
            }
        }
        trace->target_score = 0;
        const auto detecting_after_timeout{tracker->update(context(++frame))};
        waitIdle(*tracker);
        require(detecting_after_timeout.state == TrackerState::Detecting && !detecting_after_timeout.tracking,
                "watchdog did not resume Detecting on next processed input");
        prepare(0, 60); reply(false, false, {}, false);
        require(HybridTrackerDiagnosticTestAccess::counters(*tracker)[1] == 0, "no-target did not reset watchdog");
        tracker->finishRound();
        trace->target_score = 0;
        tracker->reset();
        for (int index{0}; index < 65; ++index) {
            tracker->update(context(++frame)); waitIdle(*tracker);
            require(HybridTrackerDiagnosticTestAccess::counters(*tracker)[1] == 0,
                    "Detecting gained a watchdog");
        }
        tracker->finishRound();
    }
}

void testOverwrite() {
    for (auto mode : {diagnostics::Mode::Off, diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        Recording recording{mode};
        auto trace{std::make_shared<Trace>()};
        trace->block = true;
        auto value{components(trace)};
        YoloV8Detector detector{std::move(value.yolo), std::move(value.yolo_preprocessor), 0.5f, 0.4f, 0, 1.0f};
        std::vector<std::uint64_t> executed{};
        detector.setSourceObserver([&](const AlgorithmSource &source) { executed.push_back(source.frame_id); });
        require(detector.init(), "detector init");
        require(detector.request(context(1).frame, 1), "first accepted");
        waitModel(trace, 1);
        require(detector.request(context(2).frame, 2), "推理中下一请求应被接受");
        require(detector.request(context(3).frame, 3), "pending replacement must succeed");
        {
            std::lock_guard<std::mutex> lock{trace->mutex};
            trace->release = true;
        }
        trace->cv.notify_all();
        const auto end{std::chrono::steady_clock::now() + std::chrono::seconds{2}};
        YoloResult ready{};
        while (!HybridTrackerDiagnosticTestAccess::unreadResult(detector, ready) &&
               std::chrono::steady_clock::now() < end) {
            std::this_thread::yield();
        }
        YoloResult result{};
        require(detector.get_result(result) && result.frame_id == 3, "replacement result identity incorrect");
        detector.stop();
        require(executed == std::vector<std::uint64_t>{1, 3},
                "Execution hook reported submitted or superseded input");
        require(trace->observed_source_times == std::vector<std::uint64_t>{10000, 30000},
                "replacement changed executing pixels or picked superseded input");
        if (mode != diagnostics::Mode::Off) {
            require(hasEvent(*recording.region, diagnostics::Type::ResultOverwrite, diagnostics::Reason::None),
                    "覆盖原因不可见");
            const auto events{captured(*recording.region)};
            require(std::count_if(events.begin(), events.end(), [](const auto &event) {
                return event.type == diagnostics::Type::RequestCancel
                    && event.reason == diagnostics::Reason::Superseded && event.source_tracker_frame_id == 2;
            }) == 1, "pending replacement was not accounted exactly once");
            report(*recording.region, "overwrite", "结果覆盖");
        }
    }
}

void testSubmittedSnapshotAfterNanoFailure() {
    for (auto mode : {diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        for (bool fail_search : {false, true}) {
            Recording recording{mode};
            auto trace{std::make_shared<Trace>()};
            auto config{settings()};
            config.yolo_interval = 1;
            config.iou_reset_threshold = 0;
            config.iou_calibrate_threshold = 1;
            auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
            require(tracker->init(), "snapshot tracker init");
            HybridTrackerDiagnosticTestAccess::prime(*tracker, context(1).frame, 4, 0);

            // Release even on an assertion failure, before the tracker joins its worker.
            struct InferenceBarrier {
                std::shared_ptr<Trace> trace;
                explicit InferenceBarrier(std::shared_ptr<Trace> value) : trace{std::move(value)} {
                    std::lock_guard<std::mutex> lock{trace->mutex};
                    trace->block = true;
                }
                ~InferenceBarrier() { release(); }
                void release() {
                    {
                        std::lock_guard<std::mutex> lock{trace->mutex};
                        trace->release = true;
                    }
                    trace->cv.notify_all();
                }
            } barrier{trace};

            trace->fail_searches = fail_search ? 1 : 0;
            const auto source_output{tracker->update(context(1))};
            waitModel(trace, 1);
            require(trace->searches == 1, "snapshot source did not execute exactly one NanoTrack update");
            require(source_output.consumed && source_output.tracking && source_output.display_box.is_valid,
                    "snapshot source lost its visible display box");
            if (fail_search) {
                require(source_output.info == "Predicting" && source_output.display_box.cx == 50
                            && source_output.display_box.cy == 40 && source_output.display_box.width == 20
                            && source_output.display_box.height == 20,
                        "failed NanoTrack update did not retain the previous display box");
            }
            barrier.release();
            waitIdle(*tracker);

            // Consume the real detector result on a later, successful NanoTrack update.
            // SourceContext.BoxValid is copied directly from YoloResult.source.tracker_valid.
            const auto current_output{tracker->update(context(2))};
            waitIdle(*tracker);
            require(trace->searches == 2 && current_output.info == "Tracking (nanotrack)",
                    "snapshot result was not consumed after a successful current update");
            const auto events{captured(*recording.region)};
            const auto snapshot{std::find_if(events.begin(), events.end(), [](const auto &event) {
                return event.type == diagnostics::Type::SourceContext && event.source_tracker_frame_id == 1;
            })};
            require(snapshot != events.end() && snapshot->frame_time_us == 10000
                        && snapshot->source_update_id == 1 && snapshot->request_id != 0,
                    "real submitted snapshot lost its source frame, time or request identity");
            require(((snapshot->flags & diagnostics::BoxValid) != 0) == !fail_search,
                    "real submitted tracker_valid confused a held display box with a source observation");
            require(snapshot->reason == (fail_search ? diagnostics::Reason::ContextUnavailable
                                                    : diagnostics::Reason::None),
                    "real submitted snapshot availability disagrees with NanoTrack success");
            if (fail_search) {
                require(HybridTrackerDiagnosticTestAccess::counters(*tracker)[0] == 4,
                        "failed source snapshot gained false confirmation from the later successful update");
            }
            tracker->finishRound();
        }
    }
}

// Release the worker before tracker destruction, including failed assertions.
struct WorkerGate {
    std::shared_ptr<Trace> trace;
    explicit WorkerGate(std::shared_ptr<Trace> value) : trace{std::move(value)} {
        std::lock_guard<std::mutex> lock{trace->mutex};
        trace->block = true;
        trace->release = false;
    }
    ~WorkerGate() { release(); }
    void release() {
        {
            std::lock_guard<std::mutex> lock{trace->mutex};
            trace->release = true;
        }
        trace->cv.notify_all();
    }
};
std::vector<diagnostics::Event> eventsOf(const Recording &recording, diagnostics::Type type,
                                      std::uint64_t update) {
    auto events{captured(*recording.region)};
    events.erase(std::remove_if(events.begin(), events.end(), [=](const auto &event) {
        return event.type != type || event.update_id != update;
    }), events.end());
    return events;
}
void testDetectingSnapshotOrder() {
    for (auto mode : {diagnostics::Mode::Off, diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        for (bool positive : {false, true}) {
            Recording recording{mode};
            auto trace{std::make_shared<Trace>()};
            trace->target_score = positive ? 0.9f : 0.0f;
            auto tracker{HybridTracker::CreateInstance(settings(), components(trace), launcher(trace))};
            require(tracker->init(), "Detecting snapshot init");
            tracker->update(context(1));
            waitIdle(*tracker);
            WorkerGate gate{trace};
            const auto output{tracker->update(context(2))};
            require(output.consumed && (output.state == TrackerState::TargetFound) == positive,
                    "saved Detecting result was lost or had the wrong sign");
            // Wait for the second frame session.
            const auto deadline{std::chrono::steady_clock::now() + std::chrono::seconds{2}};
            while (trace->begins < 2 && std::chrono::steady_clock::now() < deadline) {
                std::this_thread::yield();
            }
            require(trace->begins >= 2, "B was not submitted before processing the saved result");
            if (mode != diagnostics::Mode::Off) {
                const auto reads{eventsOf(recording, diagnostics::Type::ResultRead, 2)};
                const auto requests{eventsOf(recording, diagnostics::Type::RequestDecision, 2)};
                require(reads.size() == 1 && requests.size() == 1
                            && reads[0].mono_ns <= requests[0].mono_ns
                            && (requests[0].flags & diagnostics::Complete)
                            && reads[0].request_id != requests[0].request_id
                            && reads[0].source_tracker_frame_id == 1
                            && reads[0].frame.capture_id == 1 && reads[0].frame_time_us == 10000
                            && requests[0].source_tracker_frame_id == 2 && requests[0].frame.capture_id == 2,
                        "Detecting did not read A once before admitting B with separate provenance");
                if (positive) {
                    const auto lookup{eventsOf(recording, diagnostics::Type::HistoryLookup, 2)};
                    require(lookup.size() == 1 && lookup[0].request_id == reads[0].request_id
                                && requests[0].mono_ns <= lookup[0].mono_ns,
                            "Detecting recovered A before submitting B or used B's identity");
                }
            }
            gate.release();
            waitIdle(*tracker);
            tracker->finishRound();
        }
        Recording recording{mode};
        auto trace{std::make_shared<Trace>()};
        auto tracker{HybridTracker::CreateInstance(settings(), components(trace), launcher(trace))};
        require(tracker->init(), "empty snapshot init");
        WorkerGate gate{trace};
        tracker->update(context(1));
        waitModel(trace, 1);
        const auto output{tracker->update(context(2))};
        require(output.consumed && output.state == TrackerState::Detecting && trace->templates == 0,
                "empty snapshot waited for or invented an inference result");
        if (mode != diagnostics::Mode::Off) {
            require(eventsOf(recording, diagnostics::Type::ResultRead, 2).empty(),
                    "empty snapshot invented a read");
            const auto requests{eventsOf(recording, diagnostics::Type::RequestDecision, 2)};
            require(requests.size() == 1 && (requests[0].flags & diagnostics::Complete),
                    "empty snapshot did not keep the pending submission opportunity");
        }
        gate.release();
        tracker->finishRound();
    }
}

struct SnapshotHook {
    explicit SnapshotHook(std::function<void()> callback) {
        HybridTrackerDiagnosticTestAccess::snapshot_hook = std::move(callback);
    }
    ~SnapshotHook() { HybridTrackerDiagnosticTestAccess::snapshot_hook = {}; }
};
void testFallbackCadence() {
    for (int interval : {4, 2}) {
        for (bool backlog : {false, true}) {
            Recording recording{diagnostics::Mode::Detail};
            auto trace{std::make_shared<Trace>()};
            trace->target_score = 0;
            auto config{settings()};
            config.yolo_interval = interval;
            auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
            require(tracker->init(), "fallback cadence init");
            HybridTrackerDiagnosticTestAccess::prime(*tracker, context(99).frame);
            HybridTrackerDiagnosticTestAccess::advanceTo(*tracker, 99);
            WorkerGate gate{trace};
            tracker->update(context(100));
            waitModel(trace, 1);
            if (backlog) {
                for (int id{101}; id <= 104; ++id) { tracker->update(context(id)); }
            }
            gate.release();
            waitIdle(*tracker);
            if (!backlog) {
                for (int id{101}; id <= 104; ++id) {
                    tracker->update(context(id));
                    waitIdle(*tracker);
                }
                const auto reads{eventsOf(recording, diagnostics::Type::ResultRead, 101)};
                const auto requests{eventsOf(recording, diagnostics::Type::RequestDecision, 101)};
                require(reads.size() == 1 && requests.size() == 1 && reads.front().mono_ns <= requests.front().mono_ns,
                        "miss did not precede fallback request");
            }
            const std::vector<int> expected{backlog ? std::vector<int>{0, 1}
                : interval == 4 ? std::vector<int>{0, 1, 0} : std::vector<int>{0, 1, 0, 1, 0}};
            std::vector<int> stages{};
            for (const auto &event : captured(*recording.region)) {
                if (event.type == diagnostics::Type::DetectStage) { stages.push_back(event.values[0]); }
            }
            require(stages == expected && trace->observed_source_times.back() == 1040000
                    && trace->observed_source_times[1] == (backlog ? 1040000u : 1010000u)
                    && eventsOf(recording, diagnostics::Type::RequestDecision, 104).size() == 1,
                    "wrong search sequence, replacement or interval");
            tracker->finishRound();
        }
    }
}

void testIntervalTimeout() {
    for (int interval : {4, 2}) {
        Recording recording{diagnostics::Mode::Basic};
        auto config{settings()};
        require(config.yolo_interval == 4 && config.lost_max_count == 5, "tracker defaults changed");
        config.yolo_interval = interval;
        auto trace{std::make_shared<Trace>()};
        trace->target_score = 0;
        auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
        require(tracker->init(), "timeout setup");
        for (int id{1}; id <= 8; ++id) {
            tracker->update(context(id));
            waitIdle(*tracker);
            require(trace->calls == id, "acquisition skipped an update");
        }
        tracker->reset();
        HybridTrackerDiagnosticTestAccess::prime(*tracker, context(1).frame);
        WorkerGate gate{trace};
        const int timeout{interval == 4 ? 61 : 31};
        for (int id{1}; id <= timeout; ++id) {
            tracker->update(context(id));
            const auto counts{HybridTrackerDiagnosticTestAccess::counters(*tracker)};
            require(counts[2] == (id < timeout) && counts[1] == (id < timeout ? id : 0), "wrong timeout boundary");
        }
        gate.release();
        tracker->finishRound();
        // The diagnostic update ID spans rounds. Eight acquisition calls preceded reset.
        for (int id{1}; id <= 12; ++id) {
            const auto requests{eventsOf(recording, diagnostics::Type::RequestDecision, id + 8)};
            require(requests.size() == (id % interval == 0 ? 1u : 0u), "ordinary cadence shifted");
        }
    }
}

void testTrackingSnapshotOrderAndEarlyReturns() {
    for (auto mode : {diagnostics::Mode::Off, diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        for (bool submit : {false, true}) {
            Recording recording{mode};
            auto trace{std::make_shared<Trace>()};
            auto config{settings()};
            config.yolo_interval = submit ? 1 : 2;
            auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
            require(tracker->init(), "Tracking snapshot init");
            HybridTrackerDiagnosticTestAccess::prime(*tracker, context(1).frame, 3, 8);
            YoloResult saved{};
            saved.frame_id = 700; saved.request_id = 9001; saved.source_update_id = 21;
            saved.source.capture_time_us = 1234;
            HybridTrackerDiagnosticTestAccess::result(*tracker, saved);
            int snapshots{};
            SnapshotHook hook{[&] {
                ++snapshots;
                require(trace->searches == 1, "Tracking snapshot preceded current NanoTrack observation");
            }};
            const auto output{tracker->update(context(1))};
            require(snapshots == 1 && output.consumed && output.tracking,
                    "Tracking skipped its one snapshot on a submission or interval frame");
            require(HybridTrackerDiagnosticTestAccess::counters(*tracker)[0] == 4
                        && HybridTrackerDiagnosticTestAccess::counters(*tracker)[1] == 0,
                    "saved negative result changed original lost/watchdog counters");
            waitIdle(*tracker);
            require((trace->begins > 0) == submit, "Tracking changed submission cadence");
            if (mode != diagnostics::Mode::Off) {
                const auto reads{eventsOf(recording, diagnostics::Type::ResultRead, 1)};
                const auto decisions{eventsOf(recording, submit ? diagnostics::Type::RequestDecision
                                                               : diagnostics::Type::RequestSkipped, 1)};
                require(reads.size() == 1 && reads[0].request_id == 9001 && reads[0].frame_time_us == 1234
                            && reads[0].source_update_id == 21 && decisions.size() == 1
                            && reads[0].mono_ns <= decisions[0].mono_ns,
                        "Tracking did not preserve saved identity/read-before-request on both cadence paths");
            }
            tracker->finishRound();
        }
        Recording recording{mode};
        auto trace{std::make_shared<Trace>()};
        auto tracker{HybridTracker::CreateInstance(settings(), components(trace), launcher(trace))};
        require(tracker->init(), "early-return snapshot init");
        HybridTrackerDiagnosticTestAccess::prime(*tracker, context(1).frame);
        tracker->update(context(1));
        YoloResult saved{}; saved.frame_id = 1; saved.request_id = 9002;
        HybridTrackerDiagnosticTestAccess::result(*tracker, saved);
        int snapshots{};
        SnapshotHook hook{[&] { ++snapshots; }};
        require(tracker->update(context(1)).consumed, "repeated timestamp suppressed image and state");
        require(!tracker->update({}).consumed, "invalid frame was accepted");
        HybridTrackerDiagnosticTestAccess::jump(*tracker, 0, -1, -1);
        // One jump reaches the original persistent-jump early return.
        for (unsigned frame{2}; frame <= static_cast<unsigned>(settings().jump_tolerance + 1); ++frame) {
            tracker->update(context(frame));
        }
        require(snapshots == settings().jump_tolerance - 1,
                "invalid/repeated/persistent-jump early returns consumed an extra snapshot");
        tracker->finishRound();
    }
}
void testCompletionAfterSnapshot() {
    for (auto mode : {diagnostics::Mode::Off, diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        for (bool save_positive : {false, true}) {
            Recording recording{mode};
            auto trace{std::make_shared<Trace>()};
            auto tracker{HybridTracker::CreateInstance(settings(), components(trace), launcher(trace))};
            require(tracker->init(), "after-snapshot init");
            WorkerGate gate{trace};
            tracker->update(context(1));
            waitModel(trace, 1);
            if (save_positive) {
                YoloResult saved{};
                saved.frame_id = 1; saved.request_id = 9003; saved.source_update_id = 1;
                saved.has_target = true; saved.best.box = {40, 30, 20, 20};
                saved.source.capture_time_us = 10000; saved.source.width = 100; saved.source.height = 80;
                HybridTrackerDiagnosticTestAccess::result(*tracker, saved);
            }
            int snapshots{};
            {
                SnapshotHook hook{[&] {
                    ++snapshots;
                    gate.release();
                    waitIdle(*tracker);
                }};
                const auto output{tracker->update(context(2))};
                require(snapshots == 1 && trace->begins == 1,
                        "completion in the read/request gap was cleared, retried or admitted over unread output");
                require((output.state == TrackerState::TargetFound) == save_positive
                            && trace->templates == (save_positive ? 1 : 0),
                        "late output replaced empty/A snapshot or rejected request discarded saved A");
            }
            if (mode != diagnostics::Mode::Off) {
                const auto reads{eventsOf(recording, diagnostics::Type::ResultRead, 2)};
                const auto requests{eventsOf(recording, diagnostics::Type::RequestDecision, 2)};
                require(reads.size() == (save_positive ? 1u : 0u)
                            && (!save_positive || reads[0].request_id == 9003)
                            && requests.size() == 1 && requests[0].reason == diagnostics::Reason::UnreadResult
                            && !(requests[0].flags & diagnostics::Complete),
                        "after-snapshot completion lost its unread rejection or was read a second time");
            }
            const auto template_count{trace->templates.load()};
            tracker->update(context(3));
            waitIdle(*tracker);
            if (mode != diagnostics::Mode::Off) {
                const auto reads{eventsOf(recording, diagnostics::Type::ResultRead, 3)};
                require(reads.size() == 1 && reads[0].request_id != 9003
                            && reads[0].source_tracker_frame_id == 1 && reads[0].frame_time_us == 10000
                            && reads[0].box[2] > 0 && (reads[0].flags & diagnostics::HasTarget),
                        "later update lost or modified the real worker completion");
            }
            require(!save_positive || trace->templates == template_count,
                    "saved positive A was initialized twice");
            tracker->finishRound();
        }
    }
}
void testRequestOverlapsRecoveryAndRoundCleanup() {
    for (auto mode : {diagnostics::Mode::Off, diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        Recording recording{mode};
        auto trace{std::make_shared<Trace>()};
        auto tracker{HybridTracker::CreateInstance(settings(), components(trace), launcher(trace))};
        require(tracker->init(), "recovery overlap init");
        auto first{context(1)};
        std::weak_ptr<const Frame> old_frame{first.frame};
        tracker->update(first);
        first.frame.reset();
        waitIdle(*tracker);
        {
            std::lock_guard<std::mutex> lock{trace->mutex};
            trace->block_template = true;
        }
        auto update{std::async(std::launch::async, [&] { return tracker->update(context(2)); })};
        // This gate has its own timeout, so failed assertions cannot strand the update's future.
        {
            std::unique_lock<std::mutex> lock{trace->mutex};
            require(trace->cv.wait_for(lock, std::chrono::seconds{2}, [&] { return trace->template_entered; }),
                    "saved-result initialization did not enter its bounded gate");
        }
        waitIdle(*tracker);
        require(trace->begins == 2 && update.wait_for(std::chrono::milliseconds{0}) != std::future_status::ready,
                "current request did not finish inference while saved-result recovery was blocked");
        {
            std::lock_guard<std::mutex> lock{trace->mutex};
            trace->release_template = true;
        }
        trace->cv.notify_all();
        require(update.wait_for(std::chrono::seconds{2}) == std::future_status::ready,
                "recovery did not finish after release");
        require(update.get().state == TrackerState::TargetFound, "recovery overlap changed initialization");
        if (mode != diagnostics::Mode::Off) {
            const auto requests{eventsOf(recording, diagnostics::Type::RequestDecision, 2)};
            const auto lookups{eventsOf(recording, diagnostics::Type::HistoryLookup, 2)};
            const auto reads{eventsOf(recording, diagnostics::Type::ResultRead, 2)};
            require(requests.size() == 1 && lookups.size() == 1 && reads.size() == 1
                        && requests[0].mono_ns <= lookups[0].mono_ns
                        && lookups[0].request_id == reads[0].request_id,
                    "recovery history lookup preceded the current request or used its identity");
        }
        // OFF occurs only after update returns, with B still unread in the detector.
        tracker->finishRound();
        tracker->reset();
        require(old_frame.expired(), "OFF/reset retained an old-round history image");
        const auto output{tracker->update(context(1))};
        require(output.state == TrackerState::Detecting && trace->templates == 1,
                "new round reused the old unread result when frame numbering restarted");
        tracker->finishRound();
        tracker.reset();
        require(trace->unsafe_destroy == 0 && trace->active == 0,
                "round cleanup destroyed model resources while inference was active");
        for (const auto &count : trace->destroyed) {
            require(count == 1, "round cleanup leaked a model/preprocessor resource");
        }
    }
}

void testOffWithExecutingCurrentRequest() {
    for (auto mode : {diagnostics::Mode::Off, diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        Recording recording{mode};
        auto trace{std::make_shared<Trace>()};
        auto tracker{HybridTracker::CreateInstance(settings(), components(trace), launcher(trace))};
        require(tracker->init(), "OFF executing-request init");
        tracker->update(context(1));
        waitIdle(*tracker);
        WorkerGate gate{trace};
        tracker->update(context(2));
        waitModel(trace, 2);
        auto off{std::async(std::launch::async, [&] { tracker->finishRound(); })};
        require(off.wait_for(std::chrono::milliseconds{0}) != std::future_status::ready,
                "OFF returned while the current request still owned model inputs");
        gate.release();
        require(off.wait_for(std::chrono::seconds{2}) == std::future_status::ready,
                "OFF did not join the current inference before its deadline");
        off.get();
        tracker->reset();
        const auto output{tracker->update(context(1))};
        require(output.state == TrackerState::Detecting && trace->templates == 1,
                "executing OFF request initialized the next round");
        tracker->finishRound();
    }
}

void testUnreadResultAdmission() {
    for (auto mode : {diagnostics::Mode::Off, diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        Recording recording{mode};
        auto trace{std::make_shared<Trace>()};
        auto value{components(trace)};
        YoloV8Detector detector{std::move(value.yolo), std::move(value.yolo_preprocessor), 0.5f, 0.4f, 0, 1.0f};
        require(detector.init(), "unread-result detector init");
        SourceComparison source{};
        source.generation = 17;
        source.frame_id = 101;
        source.update_id = 23;
        source.capture_time_us = 10000;
        source.width = 100;
        source.height = 80;
        source.tracker_box = {10, 20, 30, 40};
        source.prediction_box = {11, 21, 31, 41};
        source.tracker_valid = true;
        source.prediction_valid = false;
        require(detector.request(context(1).frame, 101, {}, source), "unread-result first request rejected");
        const auto wait_unread{[&](YoloResult &result) {
            const auto deadline{std::chrono::steady_clock::now() + std::chrono::seconds{2}};
            while (!HybridTrackerDiagnosticTestAccess::unreadResult(detector, result)
                   && std::chrono::steady_clock::now() < deadline) {
                std::this_thread::yield();
            }
            require(HybridTrackerDiagnosticTestAccess::unreadResult(detector, result),
                    "detector did not complete an unread result before the deadline");
        }};
        YoloResult before{};
        wait_unread(before);
        require(before.frame_id == 101 && before.has_target && before.request_id != 0 && !detector.isBusy(),
                "unread-result prerequisite was not an idle detector with a completed positive result");
        require(!detector.request(context(2).frame, 202), "new request overwrote an unread completed result");
        YoloResult after{};
        require(detector.get_result(after), "rejected submission made the original result unreadable");
        require(after.frame_id == before.frame_id && after.request_id == before.request_id
                    && after.source_update_id == before.source_update_id
                    && after.source_identity.capture_id == before.source_identity.capture_id
                    && after.source_identity.round_id == before.source_identity.round_id
                    && after.source_identity.driver_sequence == before.source_identity.driver_sequence
                    && after.source_identity.flags == before.source_identity.flags
                    && after.has_target == before.has_target && after.best.box == before.best.box
                    && after.best.score == before.best.score && after.best.classId == before.best.classId
                    && after.reason == before.reason,
                "rejected submission modified the original completed result");
        require(after.source.generation == source.generation && after.source.frame_id == source.frame_id
                    && after.source.update_id == source.update_id
                    && after.source.capture_time_us == source.capture_time_us
                    && after.source.width == source.width && after.source.height == source.height
                    && after.source.tracker_box == source.tracker_box
                    && after.source.prediction_box == source.prediction_box
                    && after.source.tracker_valid == source.tracker_valid
                    && after.source.prediction_valid == source.prediction_valid,
                "rejected submission modified the original source metadata");
        require(trace->calls == 1 && !detector.get_result(after),
                "rejected request executed inference or original result was consumed twice");
        if (mode != diagnostics::Mode::Off) {
            const auto events{captured(*recording.region)};
            require(std::any_of(events.begin(), events.end(), [](const auto &event) {
                return event.type == diagnostics::Type::RequestDecision
                    && event.source_tracker_frame_id == 202 && event.reason == diagnostics::Reason::UnreadResult
                    && event.values[2] == 1 && !(event.flags & diagnostics::Complete);
            }), "unread-result rejection reason was not recorded");
        }
        require(detector.request(context(2).frame, 202), "result consumption did not restore request admission");
        wait_unread(after);
        require(detector.get_result(after) && after.frame_id == 202 && after.request_id != before.request_id,
                "admission did not resume with the new request identity after consumption");
        detector.stop();
        require(trace->calls == 2 && trace->observed_source_times == std::vector<std::uint64_t>{10000, 20000},
                "rejected request executed or post-consumption request used the wrong image");
    }
}
class LatestSource final : public FrameSource {
public:
    bool start() override { return true; }
    bool stop() override { return true; }
    bool isRunning() const override { return true; }
    bool getImageSize(int &w, int &h) const override {
        w = 100;
        h = 80;
        return true;
    }
    bool waitFrame(FrameRef &frame, std::chrono::microseconds) override { return take(frame); }
    bool tryFrame(FrameRef &frame) override { return take(frame); }
    bool take(FrameRef &frame) {
        if (frames.empty()) {
            return false;
        }
        frame = std::move(frames.front());
        frames.pop_front();
        return true;
    }
    void configureRecording(bool, const std::string &, const std::string &) override {}
    std::deque<FrameRef> frames{};
};
void testLatestFrames() {
    Recording recording{diagnostics::Mode::Basic};
    LatestSource source{};
    for (unsigned id{1}; id <= 3; ++id) {
        source.frames.push_back(context(id).frame);
    }
    FrameRef chosen{};
    require(waitForLatestFrame(source, chosen, std::chrono::milliseconds{1}), "latest source");
    require(chosen->diagnosticIdentity().capture_id == 3, "selected wrong frame");
    std::vector<std::uint64_t> skipped{};
    for (const auto &value : captured(*recording.region)) {
        if (value.type == diagnostics::Type::FrameSkip) {
            skipped.push_back(value.frame.capture_id);
        }
    }
    require(skipped == std::vector<std::uint64_t>{1, 2}, "节点实际丢弃身份不完整");
}
void testTimeAndPublication() {
    Recording recording{diagnostics::Mode::Basic};
    auto trace{std::make_shared<Trace>()};
    auto tracker{HybridTracker::CreateInstance(settings(), components(trace), launcher(trace))};
    require(tracker->init(), "time init");
    tracker->update(context(1));
    waitIdle(*tracker);
    tracker->update(context(2));
    waitIdle(*tracker);
    trace->search_delay_ms = 30;
    auto input{context(3)};
    tracker->update(input);
    waitIdle(*tracker);
    bool duration_known{};
    for (const auto &value : captured(*recording.region)) {
        if (value.type == diagnostics::Type::UpdateEnd &&
            value.prediction_us == static_cast<std::uint64_t>(input.now_us) && value.duration_ns >= 30000000) {
            duration_known = true;
        }
    }
    require(duration_known, "长调用覆盖了预测时间或缺少单调耗时");
    auto publication{diagnostics::event(diagnostics::Type::PublishStart)};
    publication.prediction_us = input.now_us;
    bool thrown{};
    try {
        diagnostics::observePublication(publication, [] { throw std::runtime_error{"publish injected"}; });
    } catch (const std::runtime_error &) {
        thrown = true;
    }
    require(thrown && hasEvent(*recording.region, diagnostics::Type::PublishEnd, diagnostics::Reason::PublishException),
            "发布异常未保留原传播行为");
    diagnostics::observePublication(publication, [] {});
    require(hasEvent(*recording.region, diagnostics::Type::PublishEnd, diagnostics::Reason::None), "发布正常返回缺失");
    tracker->finishRound();
    tracker.reset();
    report(*recording.region, "publication", "发布异常");
}
void testUnknownFrameTime() {
    Recording recording{diagnostics::Mode::Basic};
    auto trace{std::make_shared<Trace>()};
    auto tracker{HybridTracker::CreateInstance(settings(), components(trace), launcher(trace))};
    require(tracker->init(), "unknown time init");
    FrameContext input{};
    input.now_us = 100;
    require(!tracker->update(input).consumed, "空输入被算法消费");
    tracker->finishRound();
    tracker.reset();
    std::uint32_t boundaries{};
    for (const auto &value : captured(*recording.region)) {
        if (value.type == diagnostics::Type::UpdateStart || value.type == diagnostics::Type::UpdateEnd) {
            require(value.frame_time_us == 0 && !(value.flags & diagnostics::FrameTimeKnown),
                    "没有帧的输入伪造已知时间");
            ++boundaries;
        }
    }
    require(boundaries == 2, "空输入起止记录缺失");
}
void testCapturePredictionGeometry() {
    for (const bool enable_dcf : {false, true}) {
        auto trace{std::make_shared<Trace>()};
        auto config{settings()};
        config.enable_dcf = enable_dcf;
        config.yolo_interval = 1000;
        auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
        require(tracker->init(), "capture prediction init");
        const cv::Rect2f accepted{40.25f, 30.5f, 20.5f, 30.25f};
        require(HybridTrackerDiagnosticTestAccess::acceptedMotion(*tracker, context(1).frame, accepted),
            "capture prediction motion seed failed");
        trace->fail_searches = 1;
        const auto output{tracker->update(context(2))};
        require(output.tracking && output.observation_box.width > 0 && output.observation_box.height > 0,
            "missed measurement invalidated the capture prediction");
        require(std::abs(output.observation_box.x - accepted.x) < 1e-5
            && std::abs(output.observation_box.y - accepted.y) < 1e-5
            && std::abs(output.observation_box.width - accepted.width) < 1e-5
            && std::abs(output.observation_box.height - accepted.height) < 1e-5,
            "capture prediction changed the accepted center-to-top-left geometry or size");
        tracker->finishRound();
    }
}
void testFailedRecoveryClearsPrediction() {
    for (const bool enable_dcf : {false, true}) {
        Recording recording{diagnostics::Mode::Basic};
        auto trace{std::make_shared<Trace>()};
        auto config{settings()};
        config.enable_dcf = enable_dcf;
        config.yolo_interval = 1000;
        config.jump_tolerance = 1;
        auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
        require(tracker->init(), "failed recovery init");
        require(HybridTrackerDiagnosticTestAccess::acceptedMotion(
            *tracker, context(1).frame, {40, 30, 20, 20}), "failed recovery motion seed failed");
        HybridTrackerDiagnosticTestAccess::jump(*tracker, 1, -1, -1);
        (void)tracker->update(context(2));
        require(HybridTrackerDiagnosticTestAccess::hasPrediction(*tracker),
            "ordinary reacquisition lost its retained prediction");
        trace->preprocess_error = 1;
        for (std::uint64_t id{3}; id <= 12; ++id) {
            YoloResult result{};
            result.frame_id = id - 1;
            result.source.width = 100;
            result.source.height = 80;
            result.source.capture_time_us = (id - 1) * 10000;
            result.has_target = true;
            result.best.box = {40, 30, 20, 20};
            HybridTrackerDiagnosticTestAccess::result(*tracker, std::move(result));
            (void)tracker->update(context(id));
            waitIdle(*tracker);
            require(HybridTrackerDiagnosticTestAccess::hasPrediction(*tracker) == (id < 12),
                "ten-failure boundary did not clear the predictor and accepted size together");
        }
        tracker->finishRound();
    }
}
void testDcfDisplayCandidateSkipsCenterSmoothing() {
    const auto first{context(1)};
    const auto second{context(2)};
    const cv::Rect2f seed{4, 6, 20, 22};
    for (const bool enable_dcf : {false, true}) {
        auto reference_trace{std::make_shared<Trace>()};
        auto reference_components{components(reference_trace)};
        NanoDcfTracker::Params reference_params{};
        reference_params.enable_dcf = enable_dcf;
        NanoDcfTracker reference{reference_params, std::make_unique<NanoTracker>(
            std::move(reference_components.nano), std::move(reference_components.nano_preprocessor))};
        require(reference.init(first.frame, seed), "candidate reference initialization failed");
        cv::Rect2f raw{};
        reference_trace->nano_shift = 5.0f;
        require(reference.update(second.frame, raw), "candidate reference update failed");

        auto trace{std::make_shared<Trace>()};
        auto config{settings()};
        config.enable_dcf = enable_dcf;
        config.yolo_interval = 1000;
        config.max_position_jump = 10000;
        config.max_size_jump_ratio = 10000;
        cv::Rect2f expected{raw};
        if (!enable_dcf) {
            CenterKalmanFilter filter{CenterKalmanFilter::Params{config.kf_r_pos, config.kf_q_a}};
            const cv::Point2f seed_center{seed.x + seed.width / 2.0f, seed.y + seed.height / 2.0f};
            filter.initialize(seed_center, static_cast<int64_t>(first.frame->timestampUs()));
            const cv::Point2f raw_center{raw.x + raw.width / 2.0f, raw.y + raw.height / 2.0f};
            const auto prediction{filter.predictOnly(static_cast<int64_t>(second.frame->timestampUs()))};
            const auto divergence{std::hypot(prediction.x - raw_center.x, prediction.y - raw_center.y)};
            const cv::Point2f center{divergence > config.dcf_max_div_factor * (raw.width + raw.height) / 2.0
                ? raw_center : filter.update(raw_center, static_cast<int64_t>(second.frame->timestampUs()))};
            expected = {center.x - raw.width / 2.0f, center.y - raw.height / 2.0f, raw.width, raw.height};
        }

        auto tracker{HybridTracker::CreateInstance(config, components(trace), launcher(trace))};
        require(tracker->init(), "candidate test init");
        require(HybridTrackerDiagnosticTestAccess::acceptedMotion(*tracker, first.frame, seed),
            "candidate test motion seed failed");
        trace->nano_shift = 5.0f;
        const auto output{tracker->update(second)};
        const auto buffered{HybridTrackerDiagnosticTestAccess::bufferedTrackerBox(*tracker)};
        tracker->finishRound();

        const cv::Rect2f expected_buffered{static_cast<float>(static_cast<int>(expected.x)),
            static_cast<float>(static_cast<int>(expected.y)), static_cast<float>(static_cast<int>(expected.width)),
            static_cast<float>(static_cast<int>(expected.height))};
        cv::Rect2f integer{expected_buffered};
        integer &= cv::Rect2f{0, 0, 100, 80};
        const int expected_cx{static_cast<int>(integer.x + integer.width * 0.5f + 0.5f)};
        const int expected_cy{static_cast<int>(integer.y + integer.height * 0.5f + 0.5f)};
        require(output.display_box.cx == expected_cx && output.display_box.cy == expected_cy
            && output.display_box.width == static_cast<int>(integer.width + 0.5f)
            && output.display_box.height == static_cast<int>(integer.height + 0.5f),
            "display candidate did not preserve the selected DCF-mode result");
        require(buffered == expected_buffered,
            "delayed detector comparison did not retain the display candidate");
        require(std::abs(output.observation_box.x - raw.x) > 1e-3
            || std::abs(output.observation_box.y - raw.y) > 1e-3,
            "candidate test did not distinguish the predictor from the raw measurement");
    }
}
void testModes() {
    std::array<int, 3> reference_calls{};
    const auto reference{runMode(diagnostics::Mode::Off, reference_calls)};
    for (auto mode : {diagnostics::Mode::Basic, diagnostics::Mode::Detail}) {
        std::array<int, 3> calls{};
        const auto observed{runMode(mode, calls)};
        require(calls == reference_calls, "模式改变模型调用次数");
        require(observed.size() == reference.size(), "输出长度不同");
        for (std::size_t index{}; index < observed.size(); ++index) {
            const auto &a{observed[index].first}, &b{reference[index].first};
            require(observed[index].second == reference[index].second, "分数或消息预测时间变化");
            require(a.consumed == b.consumed && a.tracking == b.tracking && a.state == b.state &&
                        a.display_box.cx == b.display_box.cx && a.display_box.cy == b.display_box.cy &&
                        a.display_box.width == b.display_box.width && a.display_box.height == b.display_box.height &&
                        a.prediction_box.cx == b.prediction_box.cx && a.prediction_box.cy == b.prediction_box.cy &&
                        a.prediction_box.width == b.prediction_box.width &&
                        a.prediction_box.height == b.prediction_box.height &&
                        a.display_box.is_valid == b.display_box.is_valid &&
                        a.prediction_box.is_valid == b.prediction_box.is_valid,
                    "模式改变真实算法输出");
        }
    }
}
} // namespace
int main(int argc, char **argv) {
    try {
        require(argc == 2, "inspector argument");
        inspector = argv[1];
        testActualInferenceObservation();
        testLatestFrames();
        testTimeAndPublication();
        testUnknownFrameTime();
        testCapturePredictionGeometry();
        testFailedRecoveryClearsPrediction();
        testDcfDisplayCandidateSkipsCenterSmoothing();
        testHistoricalArbitrationAndWatchdog();
        testOverwrite();
        testSubmittedSnapshotAfterNanoFailure();
        testUnreadResultAdmission();
        testDetectingSnapshotOrder();
        testFallbackCadence();
        testIntervalTimeout();
        testTrackingSnapshotOrderAndEarlyReturns();
        testCompletionAfterSnapshot();
        testRequestOverlapsRecoveryAndRoundCleanup();
        testOffWithExecutingCurrentRequest();
        testHistoryMissAndPartialCatchup();
        testInitFailureAndLowIou();
        testInitializationErrorCodes();
        testNanoFailureWithHighIou();
        testActualJumpCounters();
        testModes();
        std::cout << "真实模拟模型的来源淘汰、初始化、低 IoU、部分补帧和三模式检查通过\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
