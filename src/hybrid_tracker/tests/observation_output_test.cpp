#include "hybrid_tracker.h"
#include "../../tests/ros_test_support.h"
#include <cmath>
#include <iostream>

int main() {
    try {
        for (const bool enable_dcf : {false, true}) {
            auto trace{std::make_shared<ros_test::Trace>()};
            trace->target = true;
            trace->target_x = 32.5f;
            trace->target_y = 20.25f;
            trace->target_width = 20.5f;
            trace->target_height = 30.25f;
            TrackerSettings settings{};
            settings.enable_dcf = enable_dcf;
            settings.yolo_interval = 1000;
            auto tracker{HybridTracker::CreateInstance(settings, ros_test::components(trace))};
            model_test::require(tracker->init(), "observation tracker initialization");
            std::int64_t index{};
            auto update{[&]() {
                FrameContext context{};
                const auto capture{1000000 + ++index * 10000};
                context.frame = std::make_shared<ros_test::TestFrame<1>>(
                    cv::Mat{80, 100, CV_8UC1, cv::Scalar{42}}, capture);
                context.now_us = capture + 30000;
                return tracker->update(context);
            }};
            TrackerOutput output{};
            for (int attempt{}; attempt < 40 && !output.tracking; ++attempt) {
                output = update();
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
            model_test::require(output.tracking && output.reanchored,
                "successful recovery did not mark re-anchor");
            model_test::require(output.observation_box.width > 0 && output.observation_box.height > 0,
                "valid floating prediction missing");
            output = update();
            model_test::require(output.tracking, "ordinary update lost tracking");
            if (enable_dcf) {
                const auto nano_box{tracker->lastNanoBox()};
                model_test::require(std::abs(output.observation_box.x - nano_box.x) < 1e-5
                    && std::abs(output.observation_box.y - nano_box.y) < 1e-5
                    && std::abs(output.observation_box.width - nano_box.width) < 1e-5
                    && std::abs(output.observation_box.height - nano_box.height) < 1e-5,
                    "DCF did not fall back to NanoTrack on a featureless frame");
            }
            const auto before{output.observation_box};
            trace->nano_ok = false;
            output = update();
            model_test::require(output.tracking
                && std::abs(output.observation_box.x - before.x) < 1e-5
                && std::abs(output.observation_box.y - before.y) < 1e-5
                && std::abs(output.observation_box.width - before.width) < 1e-5
                && std::abs(output.observation_box.height - before.height) < 1e-5,
                "short dropout changed the projected center or retained size");
            trace->nano_ok = true;
            output = update();
            model_test::require(output.tracking, "tracking did not recover after a short dropout");
            tracker->finishRound();
            tracker->reset();
            index = 0;
            output = update();
            model_test::require(!output.tracking && !output.reanchored
                && output.state == TrackerState::Detecting,
                "fresh round retained predictor state");
        }
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n'; return 1;
    }
    return 0;
}
