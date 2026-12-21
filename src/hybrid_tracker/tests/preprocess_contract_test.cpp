#include "model_test_support.h"
#include "nano_tracker.h"
#include "yolo_detector.h"
#include "preprocess/input_validation.h"
#include "preprocess/reusable_input.h"
#include "preprocess/target_mean.h"

#include <algorithm>
#include <mutex>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <future>

// 只读检查真实内部状态，不提供可绕过生产初始化的入口。
struct NanoTrackerTestAccess {
    static std::pair<cv::Point2f, cv::Point2f> state(const NanoTracker &tracker) {
        return {tracker.center_pos, tracker.size};
    }
};
namespace {
void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}
class MockView final : public FrameReadView {
  public:
    explicit MockView(cv::Mat image) : image_{std::move(image)} {}
    int width() const noexcept override { return image_.cols; }
    int height() const noexcept override { return image_.rows; }
    FramePixelFormat pixelFormat() const noexcept override { return FramePixelFormat::Gray8; }
    std::size_t rowStrideBytes() const noexcept override { return image_.step; }
    const cv::Mat &mat() const noexcept override { return image_; }

  private:
    cv::Mat image_;
};
class MockFrame final : public Frame {
  public:
    MockFrame(int value = 20, FramePixelFormat format = FramePixelFormat::Gray8, bool map_failure = false, std::uint64_t timestamp = 123)
        : image_{80, 100, CV_8UC1, cv::Scalar{static_cast<double>(value)}}, format_{format}, map_failure_{map_failure}, timestamp_{timestamp} {
    }
    int width() const noexcept override { return image_.cols; }
    int height() const noexcept override { return image_.rows; }
    FramePixelFormat pixelFormat() const noexcept override { return format_; }
    std::uint64_t timestampUs() const noexcept override { return timestamp_; }
    std::unique_ptr<FrameReadView> mapRead() const override {
        if (map_failure_) {
            return {};
        }
        return std::make_unique<MockView>(image_);
    }

  private:
    cv::Mat image_;
    FramePixelFormat format_;
    bool map_failure_;
    std::uint64_t timestamp_;
};
class MockInput final : public PreparedModelInput {
  public:
    MockInput(std::shared_ptr<int> storage, ModelInputContract contract)
        : storage_{std::move(storage)}, contract_{std::move(contract)} {}
    const ModelInputContract &contract() const noexcept override { return contract_; }
    int value() const { return *storage_; }

  private:
    std::shared_ptr<int> storage_;
    ModelInputContract contract_;
};
PreparedInputResult prepareMock(ReusableInput<int> &cache, const ModelInputContract &contract) {
    auto storage{cache.acquire([] { return std::make_shared<int>(41); })};
    if (!storage) {
        return PreparedInputResult::failure(PreprocessError::InputBusy, "busy");
    }
    return {std::make_shared<MockInput>(std::move(storage), contract)};
}
struct SessionTrace {
    std::function<void()> before_infer{};
    std::function<void()> before_begin{};
    std::atomic<int> sessions{0};
    std::atomic<int> ended{0};
    bool fail_begin{false};
    int begins{0};
    int inferences{0};
    bool fail_model{false};
    int hit_call{0};
    int classes{4};
    int target{2};
    float hit_score{0.9f};
    bool fail_prepare{false};
    std::vector<cv::Rect> regions{};
    std::vector<int> source_pixels{};
    std::vector<std::uint64_t> source_times{};
};
class MockSession final : public YoloFrameSession {
  public:
    MockSession(std::shared_ptr<SessionTrace> trace, ModelInputContract contract)
        : trace_{std::move(trace)}, contract_{std::move(contract)} { ++trace_->sessions; }
    ~MockSession() override { --trace_->sessions; ++trace_->ended; }
    cv::Size sourceSize() const noexcept override { return {100, 80}; }
    PreprocessResult<YoloPreparedRegion> prepare(const cv::Rect &region) override {
        using Result = PreprocessResult<YoloPreparedRegion>;
        trace_->regions.push_back(region);
        const auto resolved{resolveYoloRegion(sourceSize(), region)};
        if (!resolved) {
            return Result::failure(resolved.error, resolved.message);
        }
        if (trace_->fail_prepare) {
            return Result::failure(PreprocessError::PlatformFailure, "simulated failure");
        }
        auto input{prepareMock(cache_, contract_)};
        if (!input) {
            return Result::failure(input.error, input.message);
        }
        return {YoloPreparedRegion{std::move(input.value),
                                   calculateLetterboxTransform(resolved.value.size(), {64, 64}).value}};
    }

  private:
    std::shared_ptr<SessionTrace> trace_;
    ModelInputContract contract_;
    ReusableInput<int> cache_{};
};
class MockYoloPreprocessor final : public YoloPreprocessor {
  public:
    explicit MockYoloPreprocessor(std::shared_ptr<SessionTrace> trace) : trace_{std::move(trace)} {}
    PreprocessResult<std::unique_ptr<YoloFrameSession>> beginFrame(const FrameRef &frame,
                                                                   const ModelInputContract &contract) override {
        using Result = PreprocessResult<std::unique_ptr<YoloFrameSession>>;
        if (trace_->before_begin) { trace_->before_begin(); }
        ++trace_->begins;
        if (frame) {
            const auto view{frame->mapRead()};
            trace_->source_pixels.push_back(view ? view->mat().at<std::uint8_t>(0, 0) : -1);
            trace_->source_times.push_back(frame->timestampUs());
        }
        if (trace_->fail_begin) { return Result::failure(PreprocessError::PlatformFailure, "begin failure"); }
        const auto error{validatePreprocessFrame(frame)};
        if (error != PreprocessError::None) {
            return Result::failure(error, "invalid frame");
        }
        if (!matchesImageContract(contract, 1.0f / 255.0f)) {
            return Result::failure(PreprocessError::ContractMismatch, "invalid contract");
        }
        return {std::make_unique<MockSession>(trace_, contract)};
    }

  private:
    std::shared_ptr<SessionTrace> trace_;
};
class MockYoloCalls final : public model::YoloBackend {
  public:
    explicit MockYoloCalls(std::shared_ptr<SessionTrace> trace) : trace_{std::move(trace)} {}
    model::Result<int> classCount() const override { return {trace_->classes}; }
    ModelInputContract inputContract() const override {
        return {{1, 3, 64, 64}, TensorElementType::Float32, TensorLayout::Nchw, 1.0f / 255.0f};
    }
    model::Result<model::YoloPrediction> infer(const PreparedInputRef &) override {
        if (trace_->before_infer) { trace_->before_infer(); }
        ++trace_->inferences;
        if (trace_->fail_model) {
            return model::Result<model::YoloPrediction>::failure(
                {model::ModelError::ExecutionFailure, "mock-yolo", {}, {}, {}, "injected failure"});
        }
        auto tensor{model_test::tensor({1, 4 + trace_->classes, 10})};
        // 测试数据构造期间存储尚未发布给消费者。
        float *data{const_cast<float *>(tensor.read().data())};
        data[0] = 32;
        data[10] = 32;
        data[20] = 10;
        data[30] = 10;
        data[(4 + trace_->target) * 10] = (trace_->hit_call < 0 || trace_->inferences == trace_->hit_call) ? trace_->hit_score : 0.0f;
        data[40] = 0.99f; // 目标不是 argmax；不能丢弃目标分数。
        data[1] = 32; data[11] = 32; data[21] = 10; data[31] = 10;
        data[2] = 12; data[12] = 12; data[22] = 4; data[32] = 4;
        data[(4 + trace_->target) * 10 + 2] = (trace_->hit_call < 0 || trace_->inferences == trace_->hit_call) ? trace_->hit_score - 0.1f : 0.0f;
        data[41] = 1.0f; // 高度重叠但目标低分的其他类别，不能参与 NMS。

        return {{tensor, 1, 2}};
    }

  private:
    std::shared_ptr<SessionTrace> trace_;
};
void checkPendingReplacement() {
    using namespace std::chrono_literals;
    std::promise<void> launch{};
    auto gate{launch.get_future().share()};
    auto trace{std::make_shared<SessionTrace>()}; trace->hit_call = 1;
    YoloV8Detector detector{std::make_unique<MockYoloCalls>(trace),
        std::make_unique<MockYoloPreprocessor>(trace), 0.5f, 0.5f, 2, 1.0f, 0.8f,
        [gate](std::function<void()> work) { return std::thread{[gate, work] { gate.wait(); work(); }}; }};
    require(detector.init(), "replacement init");
    std::weak_ptr<const Frame> previous{};
    SourceComparison source{};
    for (std::uint64_t id{1}; id <= 200; ++id) {
        source = {}; source.generation = 7; source.frame_id = id; source.update_id = id + 1000;
        source.capture_time_us = id * 10000; source.width = 100; source.height = 80;
        source.tracker_box = {static_cast<float>(id), 2, 10, 10}; source.tracker_valid = true;
        auto frame{std::make_shared<MockFrame>(static_cast<int>(id), FramePixelFormat::Gray8, false, id * 10000)};
        require(detector.request(frame, id, {static_cast<int>(id % 20) + 1, 2, 30, 40}, source), "pending not replaced");
        require(previous.expired(), "superseded input retained pixels");
        previous = frame;
        require(!detector.request({}, 999), "invalid replacement accepted");
    }
    source.frame_id = 999; source.tracker_box = {};
    launch.set_value();
    YoloResult result{}; bool ready{};
    const auto deadline{std::chrono::steady_clock::now() + 2s};
    while (!(ready = detector.get_result(result)) && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    detector.finishRound();
    require(ready && result.frame_id == 200 && result.source.frame_id == 200
                && result.source.update_id == 1200 && result.source.capture_time_us == 2000000
                && result.source.tracker_box.x == 200 && result.source.generation == 7,
            "replacement input/source snapshot mixed or mutable");
    require(previous.expired(), "value-only result retained pixels after cleanup");
    require(trace->begins == 1 && trace->source_pixels.front() == 200
                && trace->source_times.front() == result.source.capture_time_us
                && trace->regions.front() == cv::Rect(1, 2, 30, 40),
            "superseded input executed or search region association changed");
}

void checkContinuousReplacementProgress() {
    using namespace std::chrono_literals;
    std::promise<void> launch{}, entered{};
    auto gate{launch.get_future().share()};
    auto trace{std::make_shared<SessionTrace>()}; trace->hit_call = -1;
    std::once_flag first{};
    trace->before_begin = [&] { std::call_once(first, [&] { entered.set_value(); }); };
    YoloV8Detector detector{std::make_unique<MockYoloCalls>(trace),
        std::make_unique<MockYoloPreprocessor>(trace), 0.5f, 0.5f, 2, 1.0f, 0.8f,
        [gate](std::function<void()> work) { return std::thread{[gate, work] { gate.wait(); work(); }}; }};
    require(detector.init(), "continuous replacement init");
    std::atomic<bool> stop{};
    std::atomic<std::uint64_t> offered{};
    std::thread producer{[&] {
        for (std::uint64_t id{1}; !stop.load(); ++id) {
            SourceComparison source{};
            source.generation = 7; source.frame_id = id; source.capture_time_us = id * 10000;
            source.tracker_box = {static_cast<float>(id), 2, 10, 10}; source.tracker_valid = true;
            auto frame{std::make_shared<MockFrame>(static_cast<int>(id % 200),
                       FramePixelFormat::Gray8, false, source.capture_time_us)};
            detector.request(frame, id, {static_cast<int>(id % 20) + 1, 2, 30, 40}, source);
            offered.store(id);
        }
    }};
    const auto deadline{std::chrono::steady_clock::now() + 2s};
    while (offered.load() < 50 && std::chrono::steady_clock::now() < deadline) { std::this_thread::yield(); }
    launch.set_value();
    const bool progressed{entered.get_future().wait_for(2s) == std::future_status::ready};
    stop = true; producer.join();
    YoloResult result{}; bool ready{};
    const auto result_deadline{std::chrono::steady_clock::now() + 2s};
    while (!(ready = detector.get_result(result)) && std::chrono::steady_clock::now() < result_deadline) {
        std::this_thread::yield();
    }
    detector.stop();
    require(progressed && ready && offered >= 50, "worker waited for a quiet producer");
    const auto found{std::find(trace->source_times.begin(), trace->source_times.end(), result.source.capture_time_us)};
    require(found != trace->source_times.end() && result.frame_id == result.source.frame_id,
            "picked result lost its actual input timestamp");
    const auto index{static_cast<std::size_t>(std::distance(trace->source_times.begin(), found))};
    require(trace->source_pixels[index] == static_cast<int>(result.frame_id % 200)
                && trace->regions[index] == cv::Rect(static_cast<int>(result.frame_id % 20) + 1, 2, 30, 40)
                && result.source.tracker_box.x == static_cast<float>(result.frame_id),
            "pickup/replacement mixed pixels, ROI or source metadata");
}

void checkRoundCleanup() {
    using namespace std::chrono_literals;
    // 延迟整个工作线程，确定请求尚未执行时可以撤销。
    std::promise<void> launch_gate{};
    auto gate{launch_gate.get_future().share()};
    auto pending_trace{std::make_shared<SessionTrace>()};
    YoloV8Detector pending{std::make_unique<MockYoloCalls>(pending_trace),
        std::make_unique<MockYoloPreprocessor>(pending_trace), 0.5f, 0.5f, 2, 1.0f, 0.8f,
        [gate](std::function<void()> work) { return std::thread{[gate, work] { gate.wait(); work(); }}; }};
    require(pending.init(), "pending init");
    auto frame{std::make_shared<MockFrame>()};
    std::weak_ptr<const Frame> lifetime{frame};
    require(pending.request(frame, 1), "pending request");
    frame.reset();
    pending.finishRound();
    require(lifetime.expired(), "cancelled request retained frame");
    launch_gate.set_value();
    pending.stop();
    require(pending_trace->begins == 0, "cancelled request executed");

    for (int mode{0}; mode < 4; ++mode) {
        auto trace{std::make_shared<SessionTrace>()};
        trace->hit_call = 1;
        trace->fail_begin = mode == 1;
        trace->fail_prepare = mode == 2;
        trace->fail_model = mode == 3;
        std::promise<void> entered{}, release{};
        auto release_gate{release.get_future().share()};
        auto block{[&entered, release_gate] { entered.set_value(); release_gate.wait(); }};
        if (mode == 0) { trace->before_infer = block; } else { trace->before_begin = block; }
        YoloV8Detector detector{std::make_unique<MockYoloCalls>(trace),
            std::make_unique<MockYoloPreprocessor>(trace), 0.5f, 0.5f, 2, 1.0f};
        require(detector.init(), "cleanup init");
        require(detector.request(std::make_shared<MockFrame>(), 1), "cleanup request");
        require(entered.get_future().wait_for(2s) == std::future_status::ready, "worker did not enter");
        auto cleanup{std::async(std::launch::async, [&] { detector.finishRound(); })};
        require(cleanup.wait_for(30ms) == std::future_status::timeout, "cleanup returned before frame access ended");
        release.set_value();
        require(cleanup.wait_for(2s) == std::future_status::ready, "cleanup deadlocked");
        cleanup.get();
        require(trace->sessions == 0, "cleanup retained session");
        YoloResult result{};
        require(!detector.get_result(result), "old result survived cleanup");
        trace->before_begin = {};
        trace->before_infer = {};
        trace->fail_begin = false;
        trace->fail_prepare = false;
        trace->fail_model = false;
        trace->hit_call = trace->inferences + 1;
        require(detector.request(std::make_shared<MockFrame>(), 1), "same frame id not reusable");
        const auto deadline{std::chrono::steady_clock::now() + 2s};
        bool ready{false};
        while (!(ready = detector.get_result(result)) && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(1ms);
        }
        require(ready && result.has_target && result.frame_id == 1, "new round result incorrect");
        detector.finishRound();
        const int ended{trace->ended.load()};
        require(detector.request(std::make_shared<MockFrame>(), 1), "ready-result request");
        const auto ready_deadline{std::chrono::steady_clock::now() + 2s};
        while (trace->ended == ended && std::chrono::steady_clock::now() < ready_deadline) {
            std::this_thread::sleep_for(1ms);
        }
        require(trace->ended > ended, "result did not become ready");
        detector.finishRound();
        require(!detector.get_result(result), "ready result survived cleanup");
    }
}

YoloResult waitForFrame(YoloV8Detector &detector, std::uint64_t id) {
    using namespace std::chrono_literals;
    YoloResult result{};
    const auto deadline{std::chrono::steady_clock::now() + 5s};
    while (std::chrono::steady_clock::now() < deadline) {
        if (detector.get_result(result) && result.frame_id == id) { return result; }
        std::this_thread::sleep_for(1ms);
    }
    throw std::runtime_error("missing detector result");
}

void checkBackloggedMiss(bool restart) {
    using namespace std::chrono_literals;
    auto trace{std::make_shared<SessionTrace>()};
    std::promise<void> entered{}, resume{};
    auto gate{resume.get_future().share()};
    std::once_flag first{};
    trace->before_infer = [&] { std::call_once(first, [&] { entered.set_value(); gate.wait(); }); };
    YoloV8Detector detector{std::make_unique<MockYoloCalls>(trace),
        std::make_unique<MockYoloPreprocessor>(trace), 0.5f, 0.5f, 2, 0.5f};
    require(detector.init(), "backlog init");
    const cv::Rect roi{20, 20, 40, 40};
    auto submit{[&](int id) {
        SourceComparison source{};
        source.frame_id = id;
        source.capture_time_us = id * 1000;
        source.generation = restart && id == 100 ? 6 : 7;
        auto frame{std::make_shared<MockFrame>(id, FramePixelFormat::Gray8, false, source.capture_time_us)};
        return detector.request(frame, id, roi, source);
    }};
    require(submit(100), "initial request");
    const bool running{entered.get_future().wait_for(2s) == std::future_status::ready};
    const bool queued{submit(102) && submit(104) && !submit(103)};
    resume.set_value();
    require(running && queued, "failed to establish backlog");
    const auto result{waitForFrame(detector, 104)};
    require(result.source.frame_id == 104 && result.source.capture_time_us == 104000
            && result.source.generation == 7, "wrong fallback source");
    require(detector.needsFallbackFrame() == restart, "wrong generation reserved fallback");
    detector.finishRound();
    require(trace->source_pixels == std::vector<int>{100, 104}
            && trace->source_times == std::vector<std::uint64_t>{100000, 104000}, "stale frame used for recovery");
    require(trace->regions == std::vector<cv::Rect>{roi, restart ? roi : cv::Rect{}}
            && trace->inferences == 2, "wrong recovery passes");
}

void checkFallbackLifecycle() {
    using namespace std::chrono_literals;
    auto trace{std::make_shared<SessionTrace>()};
    YoloV8Detector failed{std::make_unique<MockYoloCalls>(trace),
        std::make_unique<MockYoloPreprocessor>(trace), 0.5f, 0.5f, 2, 0.5f, 0.8f,
        [](std::function<void()>) { return std::thread{}; }};
    require(!failed.init() && !failed.request(std::make_shared<MockFrame>(), 1), "failed startup accepted work");
    YoloV8Detector detector{std::make_unique<MockYoloCalls>(trace),
        std::make_unique<MockYoloPreprocessor>(trace), 0.5f, 0.5f, 2, 0.5f};
    require(detector.init(), "lifecycle init");
    const cv::Rect roi{20, 20, 40, 40};
    auto frame{std::make_shared<MockFrame>()};
    require(detector.request(frame, 100, roi), "crop request");
    waitForFrame(detector, 100);
    require(!detector.request(frame, 100, roi) && !detector.request(frame, 101, roi)
            && !detector.request({}, 102) && detector.needsFallbackFrame(), "rejection lost fallback");
    require(detector.request(std::make_shared<MockFrame>(21, FramePixelFormat::Gray8, false, 124), 103, roi),
            "newer request");
    waitForFrame(detector, 103);
    detector.finishRound();
    require(detector.request(frame, 1), "ordinary full image");
    waitForFrame(detector, 1);
    require(!detector.needsFallbackFrame(), "full miss chained");
    detector.finishRound();
    require(detector.request(frame, 1, roi), "restart crop");
    waitForFrame(detector, 1);
    require(detector.needsFallbackFrame(), "crop miss lost");
    detector.finishRound();
    std::promise<void> entered{}, release{};
    trace->before_infer = [&] { entered.set_value(); release.get_future().wait(); };
    require(detector.request(frame, 1, roi), "last crop");
    require(entered.get_future().wait_for(2s) == std::future_status::ready, "stop setup");
    auto stop{std::async(std::launch::async, [&] { detector.stop(); })};
    require(stop.wait_for(30ms) == std::future_status::timeout, "stop returned during inference");
    release.set_value();
    stop.get();
    require(!detector.needsFallbackFrame() && trace->sessions == 0 && trace->inferences == 5
            && trace->regions == std::vector<cv::Rect>{roi, {}, {}, roi, roi}, "stale search or active session");
}

void checkYolo(int hit_call, float score, bool fail_prepare = false, bool fail_model = false, int classes = 4, int target = 2) {
    auto trace{std::make_shared<SessionTrace>()};
    trace->classes = classes;
    trace->target = target;
    trace->hit_call = hit_call;
    trace->hit_score = score;
    trace->fail_prepare = fail_prepare;
    trace->fail_model = fail_model;
    YoloV8Detector detector{
        std::make_unique<MockYoloCalls>(trace), std::make_unique<MockYoloPreprocessor>(trace), 0.5f, 0.5f, trace->target, 0.5f};
    require(detector.init(), "模拟 YOLO 初始化失败");
    const cv::Rect roi{20, 20, 40, 40};
    const auto run = [&](std::uint64_t id, bool full_image) {
        auto frame{std::make_shared<MockFrame>(20, FramePixelFormat::Gray8, false, id)};
        require(detector.request(frame, id, roi), "request rejected");
        const auto result{waitForFrame(detector, id)};
        const bool expected_hit{!fail_prepare && !fail_model && hit_call == static_cast<int>(id - 76)
                                && score >= (full_image ? 0.5f : 0.25f)};
        require(result.has_target == expected_hit, "unexpected detection threshold");
        if (expected_hit) {
            require(result.best.classId == target && result.best.score == score, "wrong class or score");
        }
        require(detector.needsFallbackFrame() == (!expected_hit && !full_image && !fail_prepare && !fail_model),
                "wrong recovery state");
        return expected_hit;
    };
    const bool hit{run(77, false)};
    const bool fallback{!hit && !fail_prepare && !fail_model};
    run(78, fallback);
    if (fallback) { run(79, false); }
    detector.finishRound();
    require(!detector.needsFallbackFrame(), "recovery survived cleanup");
    const std::vector<cv::Rect> expected{!fallback ? std::vector<cv::Rect>{roi, roi}
                                             : std::vector<cv::Rect>{roi, {}, roi}};
    require(trace->regions == expected, "unexpected search order");
    require(trace->begins == static_cast<int>(expected.size()), "duplicate snapshot");
    require(trace->inferences == (fail_prepare ? 0 : trace->begins), "duplicate or missing inference");
}

struct NanoTrace {
    int templates{0};
    int searches{0};
    int resets{0};
    int model_resets{0};
    bool fail_model_template{false};
    bool fail_model_search{false};
    bool fail_template{false};
    bool fail_search{false};
};
class MockNanoPreprocessor final : public NanoTrackPreprocessor {
  public:
    explicit MockNanoPreprocessor(std::shared_ptr<NanoTrace> trace) : trace_{std::move(trace)} {}
    PreparedInputResult prepareTemplate(const FrameRef &, const cv::Point2f &, int,
                                        const ModelInputContract &contract) override {
        if (trace_->fail_template) {
            return PreparedInputResult::failure(PreprocessError::PlatformFailure, "template");
        }
        require(matchesImageContract(contract, 1.0f, 127), "模板契约不正确");
        return prepareMock(template_, contract);
    }
    PreparedInputResult prepareSearch(const FrameRef &, const cv::Point2f &, int,
                                      const ModelInputContract &contract) override {
        if (trace_->fail_search) {
            return PreparedInputResult::failure(PreprocessError::PlatformFailure, "search");
        }
        require(matchesImageContract(contract, 1.0f, 255), "搜索契约不正确");
        return prepareMock(search_, contract);
    }
    void reset() noexcept override { ++trace_->resets; }

  private:
    std::shared_ptr<NanoTrace> trace_;
    ReusableInput<int> template_{};
    ReusableInput<int> search_{};
};
class MockNanoCalls final : public model::NanoTrackBackend {
  public:
    explicit MockNanoCalls(std::shared_ptr<NanoTrace> trace) : trace_{std::move(trace)} {}
    model::Status setTemplate(const PreparedInputRef &) override {
        ++trace_->templates;
        if (trace_->fail_model_template) {
            return model::Status::failure({model::ModelError::ExecutionFailure, "mock-nano", {}, {}, {}, "template"});
        }
        return {true};
    }
    void reset() noexcept override { ++trace_->model_resets; }
    model::Result<model::NanoPrediction> search(const PreparedInputRef &) override {
        ++trace_->searches;
        if (trace_->fail_model_search) {
            return model::Result<model::NanoPrediction>::failure(
                {model::ModelError::ExecutionFailure, "mock-nano", {}, {}, {}, "search"});
        }
        return {{model_test::tensor({1, 2, 15, 15}), model_test::tensor({1, 4, 15, 15}, 10)}};
    }

  private:
    std::shared_ptr<NanoTrace> trace_;
};
void checkNano() {
    auto trace{std::make_shared<NanoTrace>()};
    NanoTracker tracker{std::make_unique<MockNanoCalls>(trace), std::make_unique<MockNanoPreprocessor>(trace)};
    const FrameRef frame{std::make_shared<MockFrame>()};
    trace->fail_template = true;
    tracker.init(frame, {20, 20, 20, 20});
    require(!tracker.isInitialized() && trace->templates == 0, "模板失败仍初始化或推理");
    trace->fail_template = false;
    tracker.init(frame, {20, 20, 20, 20});
    require(tracker.isInitialized() && trace->templates == 1, "模板成功未初始化");
    cv::Rect2f bbox;
    require(tracker.update(frame, bbox) > 0, "模拟搜索未通过真实输出处理");
    const auto state{NanoTrackerTestAccess::state(tracker)};
    const auto old_bbox{bbox};
    trace->fail_search = true;
    require(tracker.update(frame, bbox) < 0, "搜索失败未传播");
    require(NanoTrackerTestAccess::state(tracker) == state && bbox == old_bbox, "搜索失败修改了中心、尺寸或输出框");
    require(trace->searches == 1, "搜索预处理失败触发了模型调用");
    trace->fail_search = false;
    require(tracker.update(frame, bbox) > 0 && trace->searches == 2, "失败后无法继续搜索或租约未释放");
    const auto before_model_failure{NanoTrackerTestAccess::state(tracker)};
    const auto bbox_before_model_failure{bbox};
    trace->fail_model_search = true;
    require(tracker.update(frame, bbox) < 0, "模型失败未传播");
    require(NanoTrackerTestAccess::state(tracker) == before_model_failure && bbox == bbox_before_model_failure,
            "模型失败修改了目标状态");
    trace->fail_model_search = false;
    require(tracker.update(frame, bbox) > 0, "模型失败后不能恢复搜索");
    trace->fail_model_template = true;
    tracker.init(frame, {10, 10, 10, 10});
    require(!tracker.isInitialized(), "新模板模型失败仍初始化");
    const int model_resets{trace->model_resets};
    const int resets{trace->resets};
    tracker.reset();
    require(trace->resets == resets + 1 && !tracker.isInitialized(), "目标重置未传递");
    require(trace->model_resets == model_resets + 1, "模型模板未同步重置");
}
} // namespace

int main() {
    checkPendingReplacement();
    checkContinuousReplacementProgress();
    checkRoundCleanup();
    const ModelInputContract contract{{1, 3, 64, 64}, TensorElementType::Float32, TensorLayout::Nchw, 1.0f / 255.0f};
    require(yoloInputSize(contract).value == cv::Size(64, 64), "Jetson 尺寸解析错误");
    const ModelInputContract nhwc{{1, 640, 640, 3}, TensorElementType::Uint8, TensorLayout::Nhwc, 1.0f};
    require(matchesYoloContract(nhwc) && yoloInputSize(nhwc).value == cv::Size(640, 640), "RKNN 输入被拒绝");
    require(!matchesImageContract(nhwc, 1.0f), "NanoTrack 检查被放宽");
    for (int change{0}; change < 6; ++change) {
        auto invalid{nhwc};
        if (change == 0) { invalid.element_type = TensorElementType::Float32; }
        if (change == 1) { invalid.layout = TensorLayout::Nchw; }
        if (change == 2) { invalid.scale = 1.0f / 255.0f; }
        if (change == 3) { invalid.shape[3] = 1; }
        if (change == 4) { invalid.shape[1] = 320; }
        if (change == 5) { invalid.offset = 1; }
        require(!yoloInputSize(invalid), "非法 RKNN 契约仍提供尺寸");
    }
    for (const int target : {-1, 4}) {
        auto invalid_trace{std::make_shared<SessionTrace>()};
        bool launched{false};
        YoloV8Detector invalid{std::make_unique<MockYoloCalls>(invalid_trace),
            std::make_unique<MockYoloPreprocessor>(invalid_trace), 0.5f, 0.5f, target, 0.5f, 0.8f,
            [&](std::function<void()> body) { launched = true; return std::thread(std::move(body)); }};
        require(!invalid.init() && !launched, "非法编号启动了线程");
    }
    PreparedInputRef survivor;
    {
        ReusableInput<int> cache;
        auto first{prepareMock(cache, contract)};
        require(static_cast<bool>(first), "首次租约失败");
        require(prepareMock(cache, contract).error == PreprocessError::InputBusy, "存活结果未阻止缓存复用");
        auto alias{first.value};
        first.value.reset();
        require(prepareMock(cache, contract).error == PreprocessError::InputBusy, "最后引用尚未释放却复用缓存");
        alias.reset();
        survivor = prepareMock(cache, contract).value;
    }
    require(dynamic_cast<const MockInput &>(*survivor).value() == 41, "结果无法比预处理缓存活得更久");
    require(survivor->contract().shape == contract.shape, "输入契约无法只读查询");
    auto trace{std::make_shared<SessionTrace>()};
    MockYoloPreprocessor preprocessor{trace};
    require(preprocessor.beginFrame({}, contract).error == PreprocessError::EmptyFrame, "空帧错误未分类");
    require(preprocessor.beginFrame(std::make_shared<MockFrame>(20, FramePixelFormat::Bgr8), contract).error ==
                PreprocessError::UnsupportedFormat,
            "格式错误未分类");
    auto bad{contract};
    bad.shape[1] = 1;
    require(preprocessor.beginFrame(std::make_shared<MockFrame>(), bad).error == PreprocessError::ContractMismatch,
            "契约错误未分类");
    bad = contract;
    // 故意注入未知枚举值，验证来自其他实现的不兼容契约会被拒绝。
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    bad.layout = static_cast<TensorLayout>(99);
    require(!matchesImageContract(bad, 1.0f / 255.0f), "接受了不支持的布局");
    bad = contract;
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    bad.element_type = static_cast<TensorElementType>(99);
    require(!matchesImageContract(bad, 1.0f / 255.0f), "接受了不支持的元素类型");
    auto session{preprocessor.beginFrame(std::make_shared<MockFrame>(), contract)};
    require(session.value->prepare({-1, 0, 10, 10}).error == PreprocessError::InvalidRegion, "非法区域未拒绝");
    auto region{session.value->prepare({})};
    require(session.value->prepare({}).error == PreprocessError::InputBusy, "同一会话覆盖存活输入");
    region.value.input.reset();
    require(static_cast<bool>(session.value->prepare({10, 10, 20, 20})), "释放后无法准备下一区域");
    TargetMean mean;
    mean.initialize(std::make_shared<MockFrame>(20));
    mean.commit();
    require(mean.valid() && mean.value() == 20, "初始目标均值错误");
    mean.reset();
    require(!mean.valid(), "旧目标均值仍有效");
    mean.initialize(std::make_shared<MockFrame>(90));
    mean.commit();
    require(mean.value() == 90, "新目标复用了旧均值");
    mean.initialize(std::make_shared<MockFrame>(90, FramePixelFormat::Gray8, true));
    require(mean.value() == 114 && !mean.valid(), "映射失败回退或模板提交边界错误");
    checkFallbackLifecycle();
    checkBackloggedMiss(false);
    checkBackloggedMiss(true);
    checkYolo(1, 0.7f, false, false, 6, 4);
    checkYolo(1, 0.7f, false, false, 9000, 8999);
    checkYolo(1, 0.4f); // ROI 使用放宽阈值。
    checkYolo(2, 0.9f);
    checkYolo(3, 0.9f);
    checkYolo(2, 0.4f); // 同分数在全图被正常阈值拒绝。
    checkYolo(0, 0.0f, true);
    checkYolo(1, 0.9f, false, true);
    checkNano();
    std::cout << "Single search, state, result lifetime and error propagation checks passed\n";
}
