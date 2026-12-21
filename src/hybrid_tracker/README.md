# Shared hybrid tracker

[Project overview](../../README.md) · [Documentation index](../../docs/README.md)

This directory implements the shared detection and tracking algorithm. `HybridTracker` receives model backends, preprocessing, and frame-compatibility checks through `TrackerComponents`. Platform implementations own hardware SDK dependencies.

Read the [algorithm review](../../docs/architecture/ALGORITHM_REVIEW.md) for the current update sequence, detection scheduling, center fusion, recovery, and output semantics. The [architecture guide](../../docs/architecture/RK3576_REFACTORING_PLAN.md) explains ownership and platform boundaries. The [platform guide](../platform/README.md) covers component creation and runtime integration.

## Source entry points

| File | Responsibility |
|---|---|
| [hybrid_tracker.cpp](hybrid_tracker.cpp) | Per-frame state, recovery, detection/tracking arbitration, and output |
| [yolo_detector.cpp](yolo_detector.cpp) | Asynchronous detection requests, results, and decoding |
| [nano_tracker.cpp](nano_tracker.cpp) | NanoTrackV3 image features and bounding-box estimation |
| [dcf_tracker.cpp](dcf_tracker.cpp) | DCF/NanoTrack center fusion, the `CenterKalmanFilter`, and DCF fallback |

`HybridTracker` owns the live center filter, last accepted box size, and recovery frame cache. Detector requests copy the source frame identity and pre-update comparison values. The detector lock protects one replaceable request, the unread result and the pending fallback. Only the worker uses the active image session. After a completed crop miss it searches the next available newer frame in full, retaining no image for fallback. A tracker reset changes the round identifier without waiting for active inference. Round finish and shutdown drain active image access. All prediction and output rectangles use top-left coordinates after an explicit conversion from center and size.

## Portable verification

The standalone configuration requires a C++17 compiler, CMake, OpenCV development libraries, and threads. From the repository root:

```bash
cmake -S src/hybrid_tracker -B /tmp/drone-tracker-contracts \
  -DDRONE_TRACKER_PREPROCESS_TESTS_ONLY=ON
cmake --build /tmp/drone-tracker-contracts
ctest --test-dir /tmp/drone-tracker-contracts --output-on-failure
```

These checks use the shared tracker with injected dependencies. They do not load actual models or access cameras, NPU devices, or HDMI. Use the [build guide](../../dockerfiles/README.amd64.md#native-portable-checks) for container setup and the [regression tools](../../tests/tracking_regression/README.md) for recording-based comparisons.
