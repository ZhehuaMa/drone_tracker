#include "model/validation.h"
#include "yolo_detector.h"
#include "diagnostics/recorder.h"
#include "diagnostics/timing.h"
#include "platform/cpu_affinity.h"
#include <fstream>
#include <iostream>
#include <vector>
#include <numeric>
#include <cstring>
#include <utility>
#include "preprocess/input_validation.h"


YoloV8Detector::YoloV8Detector(std::unique_ptr<model::YoloBackend> model,
    std::unique_ptr<YoloPreprocessor> preprocessor, float conf_thresh, float nms_thresh,
                               int target_class_id, float recall_relax_ratio, float max_box_area_ratio, DetectionThreadLauncher launcher)
    : model_(std::move(model)),
      preprocessor_(std::move(preprocessor)),
      m_conf_thresh(conf_thresh),
      m_conf_thresh_current(conf_thresh),
      m_relax_ratio(recall_relax_ratio),
      m_nms_thresh(nms_thresh),
      m_max_box_area_ratio(max_box_area_ratio),
      m_target_class_id(target_class_id),
      m_launcher(std::move(launcher)),
      m_result_ready(false),
      m_stop_requested(true)
{
}

YoloV8Detector::~YoloV8Detector() { stop(); }

void YoloV8Detector::setSourceObserver(std::function<void(const AlgorithmSource &)> observer) {
    std::lock_guard<std::mutex> lock{m_mutex};
    m_source_observer = std::move(observer);
}
bool YoloV8Detector::init() {
    if (!model_ || !preprocessor_) { return false; }
    try {
        input_contract_ = model_->inputContract();
        const auto size{yoloInputSize(input_contract_)};
        const auto count{model_->classCount()};
        if (!size) {
            std::cerr << "YOLO initialization failed: " << size.message << std::endl;
            return false;
        }
        if (!count) {
            std::cerr << model::describe(count.error) << std::endl;
            return false;
        }
        if (m_target_class_id < 0 || m_target_class_id >= count.value) {
            std::cerr << "YOLO target class " << m_target_class_id << " outside 0.." << count.value - 1 << std::endl;
            return false;
        }
        class_count_ = count.value;
        input_h = size.value.height;
        input_w = size.value.width;
        m_stop_requested = false;
        m_worker_thread = cpu_affinity::start(cpu_affinity::Role::Yolo, [this] { workerThreadLoop(); }, m_launcher);
        if (!m_worker_thread.joinable()) { m_stop_requested = true; return false; }
        return true;
    } catch (const std::exception &error) {
        m_stop_requested = true;
        std::cerr << "YOLO initialization failed: " << error.what() << std::endl;
        return false;
    }
}

void YoloV8Detector::stop()
{
    auto cancelled{diagnostics::event(diagnostics::Type::RequestCancel, diagnostics::Reason::Stopped)};
    {
        std::lock_guard<std::mutex> lock{m_mutex};
        if (m_stop_requested.exchange(true)) { return; }
        if (m_new_request) {
            cancelled.request_id = m_next_request.request_id;
            cancelled.source_tracker_frame_id = m_next_request.frame_id;
            cancelled.source_update_id = m_next_request.source_update_id;
            cancelled.frame = m_next_request.identity;
        }
    }
    const auto previous{diagnostics::current_producer};
    diagnostics::current_producer = diagnostics::Producer::Control;
    if (cancelled.request_id) { diagnostics::emit(cancelled); }
    diagnostics::current_producer = previous;
    m_cv_request.notify_one();
    if (m_worker_thread.joinable()) { m_worker_thread.join(); }
    std::lock_guard<std::mutex> lock{m_mutex};
    m_next_request = {}; m_new_request = false;
    m_full_image_pending = false;
    m_latest_source.reset();
    m_last_result = {}; m_result_ready = false;
}

bool YoloV8Detector::request(const FrameRef& frame, uint64_t frame_id, const cv::Rect& roi, const SourceComparison &source)
{
    auto decision{diagnostics::event(diagnostics::Type::RequestDecision)};
    decision.request_id = ++m_request_counter;
    decision.source_update_id = diagnostics::current_update;
    decision.source_tracker_frame_id = frame_id;
    if (frame) {
        decision.frame = frame->diagnosticIdentity();
        decision.frame_time_us = frame->timestampUs();
        decision.flags |= diagnostics::FrameTimeKnown;
    }
    if (validatePreprocessFrame(frame) != PreprocessError::None) {
        decision.reason = diagnostics::Reason::InvalidInput; diagnostics::emit(decision); return false;
    }
    bool accepted{};
    auto superseded{diagnostics::event(diagnostics::Type::RequestCancel, diagnostics::Reason::Superseded)};
    {
        std::lock_guard<std::mutex> lock{m_mutex};
        decision.values[0] = m_executing; decision.values[1] = m_new_request;
        decision.values[2] = m_result_ready; decision.values[3] = m_inflight_id;
        decision.values[4] = m_next_request.request_id; decision.values[5] = m_last_result.request_id;
        if (m_cleaning) { decision.reason = diagnostics::Reason::Cleaning; }
        else if (m_stop_requested) { decision.reason = diagnostics::Reason::Stopped; }
        else if (m_result_ready) { decision.reason = diagnostics::Reason::UnreadResult; }
        else if (m_latest_source && source.generation == m_latest_source->generation
                 && (frame_id <= m_latest_source->frame_id
                     || (decision.frame_time_us && decision.frame_time_us <= m_latest_source->timestamp_us))) {
            decision.reason = diagnostics::Reason::RepeatedTime;
        } else {
            // A tracker reset can start a new generation while the old model call is still running.
            if (m_latest_source && source.generation != m_latest_source->generation) {
                m_full_image_pending = false;
            }
            m_latest_source = SourceOrder{source.generation, frame_id, decision.frame_time_us};
            if (m_new_request) {
                superseded.request_id = m_next_request.request_id;
                superseded.source_tracker_frame_id = m_next_request.frame_id;
                superseded.source_update_id = m_next_request.source_update_id;
                superseded.frame = m_next_request.identity;
                superseded.values[0] = decision.request_id;
            }
            m_next_request = {frame, frame_id, roi, decision.request_id, diagnostics::current_update,
                              decision.frame, source};
            m_new_request = true; m_result_ready = false;
            m_cv_request.notify_one(); accepted = true; decision.flags |= diagnostics::Complete;
        }
    }
    if (superseded.request_id) { diagnostics::emit(superseded); }
    diagnostics::emit(decision);
    return accepted;
}

void YoloV8Detector::finishRound() {
    auto pending{diagnostics::event(diagnostics::Type::RequestCancel, diagnostics::Reason::Cleaning)};
    auto unread{pending};
    {
        std::unique_lock<std::mutex> lock{m_mutex};
        m_cleaning = true;
        if (m_new_request) { pending.request_id = m_next_request.request_id; pending.source_tracker_frame_id = m_next_request.frame_id; pending.source_update_id = m_next_request.source_update_id; pending.frame = m_next_request.identity; }
        m_new_request = false; m_next_request = {};
        m_cv_idle.wait(lock, [this] { return !m_executing; });
        if (m_result_ready) { unread.request_id = m_last_result.request_id; unread.source_tracker_frame_id = m_last_result.frame_id; unread.source_update_id = m_last_result.source_update_id; unread.frame = m_last_result.source_identity; }
        m_full_image_pending = false;
        m_latest_source.reset();
        m_last_result = {}; m_result_ready = false; m_cleaning = false;
    }
    if (pending.request_id) { diagnostics::emit(pending); }
    if (unread.request_id) { diagnostics::emit(unread); }
}

bool YoloV8Detector::needsFallbackFrame() const {
    std::lock_guard<std::mutex> lock{m_mutex};
    return m_full_image_pending && !m_new_request && !m_result_ready;
}

bool YoloV8Detector::isBusy() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_new_request;
}

bool YoloV8Detector::get_result(YoloResult& result)
{
    {
        std::lock_guard<std::mutex> lock{m_mutex};
        if (!m_result_ready || m_cleaning) { return false; }
        result = m_last_result; m_last_result = {}; m_result_ready = false;
    }
    auto value{diagnostics::event(diagnostics::Type::ResultRead, result.reason)};
    value.request_id = result.request_id; value.source_update_id = result.source_update_id;
    value.frame_time_us = result.source.capture_time_us;
    if (result.source.capture_time_us) { value.flags |= diagnostics::FrameTimeKnown; }
    value.source_tracker_frame_id = result.frame_id; value.frame = result.source_identity;
    if (result.has_target) { value.flags |= diagnostics::HasTarget | diagnostics::BoxValid; }
    value.box = {result.best.box.x, result.best.box.y, result.best.box.width, result.best.box.height};
    value.score = result.best.score; diagnostics::emit(value);
    return true;
}
void YoloV8Detector::publishResult(const Request &request, bool has_target, const Detection &best, diagnostics::Reason reason) {
    auto overwritten{diagnostics::event(diagnostics::Type::ResultOverwrite, diagnostics::Reason::None, true)};
    {
        std::lock_guard<std::mutex> lock{m_mutex};
        if (m_result_ready) {
            overwritten.request_id = m_last_result.request_id;
            overwritten.source_tracker_frame_id = m_last_result.frame_id;
            overwritten.values[0] = request.request_id;
        }
        m_last_result = YoloResult{request.frame_id, has_target, best, request.request_id,
            request.source_update_id, request.identity, reason, request.source};
        m_full_image_pending = reason == diagnostics::Reason::NoTarget && !request.roi.empty()
                               && !m_cleaning && !m_stop_requested && m_latest_source
                               && request.source.generation == m_latest_source->generation;
        m_result_ready = true;
    }
    if (overwritten.request_id) { diagnostics::emit(overwritten); }
    auto value{diagnostics::event(diagnostics::Type::DetectEnd, reason,
        reason == diagnostics::Reason::InferenceException || reason == diagnostics::Reason::ImagePrepareFailed)};
    value.request_id = request.request_id; value.source_update_id = request.source_update_id;
    value.source_tracker_frame_id = request.frame_id; value.frame = request.identity;
    value.box = {best.box.x, best.box.y, best.box.width, best.box.height}; value.score = best.score;
    value.flags |= diagnostics::Complete | diagnostics::ScoreKnown;
    if (has_target) { value.flags |= diagnostics::HasTarget | diagnostics::BoxValid; }
    value.values[0] = m_stage_kind; value.values[1] = m_stage_index;
    diagnostics::emit(value);
}

std::pair<int, int> YoloV8Detector::getInputSize() const
{
    return {input_w, input_h};
}


void YoloV8Detector::workerThreadLoop()
{
    diagnostics::current_producer = diagnostics::Producer::Yolo;
    diagnostics::positionPoint(200);
    std::cout << "YOLO worker thread started." << std::endl;
    
    while (true)
    {
        Request req;
        std::function<void(const AlgorithmSource &)> observer{};
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv_request.wait(lock, [this] { return m_new_request || m_stop_requested; });

            if (m_stop_requested) break;

            req = std::move(m_next_request);
            m_next_request = Request{};
            m_new_request = false;
            // Apply recovery at pickup so replacement keeps the newest frame and its metadata.
            if (m_full_image_pending) {
                req.roi = {};
                m_full_image_pending = false;
            }
            m_executing = true;
            m_inflight_id = req.request_id;
            observer = m_source_observer;
        } 
        
        // 此守卫先创建，确保会话和请求帧先释放，再发布空闲通知。
        auto complete{[this, &req](void *) {
            req.frame.reset();
            std::lock_guard<std::mutex> lock{m_mutex};
            m_executing = false;
            m_inflight_id = 0;
            m_cv_idle.notify_all();
        }};
        std::unique_ptr<void, decltype(complete)> execution{this, complete};
        diagnostics::current_request = req.request_id;
        diagnostics::current_update = req.source_update_id;
        diagnostics::current_tracker_frame = req.frame_id;
        diagnostics::DetailScope detail{};
        auto started{diagnostics::event(diagnostics::Type::DetectStart)};
        started.frame = req.identity; started.source_update_id = req.source_update_id;
        started.source_tracker_frame_id = req.frame_id;
        diagnostics::emit(started);
        if (observer && req.frame) {
            try {
                observer({req.frame->recordingReceipt(), req.frame->timestampUs(),
                    req.frame->diagnosticIdentity().capture_id, req.frame_id, req.source_update_id,
                    req.request_id, req.source.generation});
            } catch (...) { /* Observations cannot change detector execution. */ }
        }
        const bool use_roi{!req.roi.empty()};
        m_stage_kind = use_roi ? 0 : 1;
        m_stage_index = 0; m_execution_reason = diagnostics::Reason::None;
        try {
            if (!req.frame) { publishResult(req, false, {}, diagnostics::Reason::InvalidInput); continue; }

            auto session_result{preprocessor_->beginFrame(req.frame, input_contract_)};
            req.frame.reset();
            if (!session_result || !session_result.value) {
                std::cerr << "YOLO beginFrame failed: " << session_result.message << std::endl;
                publishResult(req, false, {}, diagnostics::Reason::ImagePrepareFailed);
                continue;
            }
            auto &session{*session_result.value};

            m_conf_thresh_current = use_roi ? m_conf_thresh * m_relax_ratio : m_conf_thresh;
            std::vector<Detection> detections;
            detectOnImage(session, use_roi ? req.roi : cv::Rect{}, detections);
            Detection best{};
            bool has_target{false};
            for (const auto &detection : detections) {
                if (detection.classId == m_target_class_id && detection.score > best.score) {
                    best = detection;
                    has_target = true;
                }
            }
            publishResult(req, has_target, best, has_target ? diagnostics::Reason::None
                : (m_execution_reason == diagnostics::Reason::None ? diagnostics::Reason::NoTarget : m_execution_reason));

            // Release frame reference
            req.frame.reset();
        } catch (const std::exception &error) {
            req.frame.reset();
            std::cerr << "YOLO request failed: " << error.what() << std::endl;
            publishResult(req, false, {}, diagnostics::Reason::InferenceException);
        }
    }

    // std::cout << "TensorRT worker thread finished." << std::endl;
}

void YoloV8Detector::detectOnImage(YoloFrameSession &session, const cv::Rect &region,
                                   std::vector<Detection> &results) {
    m_stage = diagnostics::event(diagnostics::Type::DetectStage);
    m_stage.values[0] = m_stage_kind; m_stage.values[1] = m_stage_index++;
    m_stage.box = {static_cast<float>(region.x), static_cast<float>(region.y),
        static_cast<float>(region.width), static_cast<float>(region.height)};
    m_stage.threshold = m_conf_thresh_current;
    const auto stage_start{diagnostics::monotonicNs()};
    auto finish_stage{[this, stage_start](void *) {
        m_stage.duration_ns = diagnostics::monotonicNs() - stage_start;
        if (m_stage.reason != diagnostics::Reason::None) { m_execution_reason = m_stage.reason; }
        diagnostics::emit(m_stage);
    }};
    std::unique_ptr<void, decltype(finish_stage)> stage_guard{this, finish_stage};
    diagnostics::positionPoint(100, m_stage.values[1]);
    auto prepared{session.prepare(region)};
    diagnostics::positionPoint(101, m_stage.values[1]);
    if (!prepared || !prepared.value.input) {
        m_stage.reason = diagnostics::Reason::ImagePrepareFailed;
        std::cerr << "YOLO preprocessing failed: " << prepared.message << std::endl;
        return;
    }
    try {
        // Observed marks an actual inference attempt, including a thrown model call.
        m_stage.flags |= diagnostics::Observed;
        diagnostics::positionPoint(102, m_stage.values[1]);
        const auto output{model_->infer(prepared.value.input)};
        diagnostics::positionPoint(103, m_stage.values[1]);
        if (!output) {
            m_stage.reason = diagnostics::Reason::InferenceException;
            std::cerr << model::describe(output.error) << std::endl;
            return;
        }
        const auto checked{model::yoloPrediction({output.value.predictions}, "YoloV8Detector")};
        if (!checked || output.value.attribute_axis != checked.value.attribute_axis
            || output.value.candidate_axis != checked.value.candidate_axis) {
            m_stage.reason = diagnostics::Reason::InferenceException; return;
        }
        const auto view{output.value.predictions.read()};
        const auto &dims{output.value.predictions.descriptor.shape};
        if (dims[1] - 4 != class_count_) { m_stage.reason = diagnostics::Reason::InferenceException; return; }
        const auto resolved{resolveYoloRegion(session.sourceSize(), region)};
        if (!resolved) { m_stage.reason = diagnostics::Reason::ImagePrepareFailed; return; }
        m_stage.box = {static_cast<float>(resolved.value.x), static_cast<float>(resolved.value.y),
            static_cast<float>(resolved.value.width), static_cast<float>(resolved.value.height)};
        m_stage.flags |= diagnostics::BoxValid;
        diagnostics::positionPoint(104, m_stage.values[1]);
        postprocess(view.data(), dims, prepared.value.transform,
                    resolved.value.size(), cv::Point2f(resolved.value.x, resolved.value.y), results);
        diagnostics::positionPoint(105, m_stage.values[1]);
    } catch (const std::exception &error) {
        m_stage.reason = diagnostics::Reason::InferenceException;
        std::cerr << "YOLO inference failed: " << error.what() << std::endl;
    }
}

void YoloV8Detector::postprocess(const float* output, const TensorShape &output_dims, const LetterboxTransform& lb, const cv::Size& image_size,
    const cv::Point2f& global_offset, std::vector<Detection>& results)
{
    const std::size_t num_proposals{static_cast<std::size_t>(output_dims[2])};
    std::vector<cv::Rect2d> boxes;
    std::vector<float> scores;
    std::vector<int> class_ids;
    for (std::size_t i{0}; i < num_proposals; ++i) {
        const float score{output[(4 + static_cast<std::size_t>(m_target_class_id)) * num_proposals + i]};
        ++m_stage.counts[0];
        if (std::isfinite(score)) {
            if (!(m_stage.flags & diagnostics::ScoreKnown) || score > m_stage.highest_score) { m_stage.highest_score = score; }
            m_stage.flags |= diagnostics::ScoreKnown;
        }
        if (score >= m_conf_thresh_current) {
            ++m_stage.counts[1];
            const float cx{output[i]};
            const float cy{output[num_proposals + i]};
            const float w{output[2 * num_proposals + i]};
            const float h{output[3 * num_proposals + i]};
            const float x1{(cx - lb.left - w / 2.0f) / lb.scale_x + global_offset.x};
            const float y1{(cy - lb.top - h / 2.0f) / lb.scale_y + global_offset.y};
            const float x2{(cx - lb.left + w / 2.0f) / lb.scale_x + global_offset.x};
            const float y2{(cy - lb.top + h / 2.0f) / lb.scale_y + global_offset.y};
            if ((x2 - x1) / image_size.width <= m_max_box_area_ratio &&
                (y2 - y1) / image_size.height <= m_max_box_area_ratio) {
                ++m_stage.counts[2];
                boxes.emplace_back(x1, y1, x2 - x1, y2 - y1);
                scores.push_back(score);
                class_ids.push_back(m_target_class_id);
            }
        }
    }

    // 执行 NMS
    std::vector<int> indices;
    cv::dnn::NMSBoxes(boxes, scores, m_conf_thresh_current, m_nms_thresh, indices);

    m_stage.counts[3] = static_cast<std::uint32_t>(indices.size());
    m_stage.flags |= diagnostics::Observed | diagnostics::Complete;
    for (int idx : indices)
    {
        results.push_back({cv::Rect2f(boxes[idx]), scores[idx], class_ids[idx]});
    }
}
