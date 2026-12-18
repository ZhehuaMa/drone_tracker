# Hybrid tracker algorithm review

[Project overview](../../README.md) · [Documentation index](../README.md) · [Tracker source guide](../../src/hybrid_tracker/README.md)

## 1. Scope and components

This document describes code behavior on the current `rk3576` branch. The algorithm entry point is `HybridTracker::update()`. The platform factory assembles dependencies; the ROS node applies parameter overrides and publishes messages. Defaults below come from C++ structures and may differ from the effective YAML or launch configuration.

The pipeline has four components:

1. `YoloV8Detector` asynchronously detects the configured class for initial discovery and later tracking confirmation.
2. `NanoTracker` uses the NanoTrackV3 neural network to estimate the target box on each frame.
3. `NanoDcfTracker` combines NanoTrack dimensions with a center selected by the optional DCF, a discriminative correlation filter that locates the center in grayscale images. With DCF disabled, it returns the raw NanoTrack center.
4. `CenterKalmanFilter` estimates image-space center position and velocity. `HybridTracker` owns this one live filter, stores the last accepted width and height, and constructs all search and output rectangles as top-left boxes.

The shared algorithm receives model backends, preprocessors, and frame-compatibility checks through `TrackerComponents`. It does not load hardware SDKs directly. Jetson uses TensorRT/VPI; RK3576 uses RKNN Runtime. The logical models are YOLO, NanoTrackV3 Backbone, and Head. The Backbone extracts image features; the Head compares them. RK3576 uses separate template and search Backbone files.

## 2. Asynchronous YOLO detection

### 2.1. Requests, results, and rounds

The detector has one worker thread and at most one pending request. A new request may replace that pending request without changing an execution already in progress. Requests are rejected when a result is unread, round cleanup is underway, or the detector has stopped. The result slot retains only the latest result.

On normal entry to the detecting or tracking branch, the main thread reads one result snapshot. This releases the submission restriction imposed by an unread result. It then submits or skips the current frame's request before processing the snapshot. The same update does not read a detection that finishes later.

Requests carry source-frame and round identities, plus comparison data such as that source frame's tracking and prediction boxes. Comparison data does not own an image. Executing work, pending requests, and the recovery cache retain their own required shared frame references.

Call `finishRound()` after stopping calls to `update()`. It cancels pending work, waits until executing detection no longer accesses frames, and clears unread results. `reset()` clears algorithm state and increments the round identity. Results from older rounds cannot initialize or arbitrate the current round.

### 2.2. Detection cascade and postprocessing

Each request follows this sequence:

1. If it contains a valid ROI, detect that region first. ROI means region of interest, the part of the image inspected preferentially. This stage uses threshold `yolo_conf_threshold * yolo_recall_relax_ratio`.
2. If the ROI does not contain the target class, detect the whole image.
3. If whole-image detection also fails, use adaptive overlapping tiles. The shorter side is split in two; the longer side's count depends on the aspect ratio. Overlap is `0.2`. The first tile containing a target ends the search.

The cascade selects the first successful stage and returns that stage's highest-confidence single box. Candidates from all stages and tiles are not ranked together. There is no separate tiling switch.

Postprocessing reads only the class score selected by `target_class_id`. It restores letterbox coordinates, filters dimensions, and applies NMS. Letterboxing resizes with preserved aspect ratio and padding. NMS, or non-maximum suppression, removes highly overlapping candidate boxes. `max_box_area_ratio` separately limits candidate width and height relative to the current detection region; it does not limit area directly.

## 3. NanoTrack and center fusion

`NanoTracker` uses a `127×127` template and a `255×255` search input. Classification output has shape `[1,2,15,15]`; location output has shape `[1,4,15,15]`. Postprocessing combines scale and aspect-ratio penalties, a Hann window that favors positions near the search center, and size interpolation.

There is no `tracking_conf_threshold` parameter or fixed `0.8` score threshold controlling updates to the main pipeline. Failed search preprocessing, inference, or output-contract validation returns a negative score. The fusion tracker treats that frame as failed. Diagnostics retain the raw score.

`NanoDcfTracker` keeps NanoTrack width and height and selects a candidate center as follows:

- `enable_dcf=true`: use the grayscale DCF center. PSR, the peak strength relative to background response, indicates confidence in this center. If PSR is below its threshold or the DCF center differs too much from NanoTrack, use the NanoTrack center and retrain the DCF template. An unreadable frame also falls back to the NanoTrack center.
- `enable_dcf=false`: return the raw NanoTrack center.

Both paths use center-deviation threshold `dcf_max_div_factor * (width + height) / 2`. With DCF enabled, `NanoDcfTracker` applies it to the DCF and NanoTrack centers. With DCF disabled, `HybridTracker` copies its live `CenterKalmanFilter`, predicts at the frame's capture time, and evaluates the same threshold on that copy. If the NanoTrack center is farther than the threshold, the provisional filter resets to NanoTrack; otherwise it applies provisional smoothing. The copy is committed only if the resulting candidate passes arbitration.

## 4. Per-frame processing and states

### 4.1. Input checks and cache

1. Check the frame, components, and platform compatibility. Frame timestamps must increase strictly. Repeated or backward timestamps return `consumed=true` so state and debug images remain independent. The ROS observation builder suppresses only the repeated or backward box and records the reason.
2. Project the live center filter to the frame's capture time and combine it with the last accepted width and height. The tracker converts `(center_x, center_y, width, height)` explicitly to a top-left rectangle before using it for ROI, jump comparisons, or output.
3. Add the frame to the recovery cache, retaining at most `frame_buffer_size` frames. The cache supplies source images when detection arrives late.
4. Enter the detecting or tracking branch according to tracker initialization state.

The tracking thread owns the live filter, accepted size, and recovery cache. The detector worker owns no mutable predictor state. A request carries only value-only copies of the source frame identity, capture time, pre-update prediction, and tracking observation.

### 4.2. Uninitialized: discovery and catch-up

Before initialization, each valid update attempts a YOLO request. With a Kalman prediction, the ROI expansion factor is `roi_scale_factor * 1.5`. Without a prediction, detection starts with the whole image.

A positive detection from the current round requires its source image to remain in the cache. Initialize `NanoDcfTracker` on that source image using the detection box, then track subsequent cached images in timestamp order. This catch-up replay advances the delayed detection to the current frame.

For example, detection of frame 100 may be read during the frame-104 update. If frame 100 remains cached, initialize there and process frames 101–104. If frame 100 has been evicted, frame 104 cannot substitute for it during initialization.

Successful initialization seeds a temporary `CenterKalmanFilter` from the source detection and then applies each successful catch-up measurement in capture order. Only after initialization succeeds does the tracker replace its live filter and accepted size. A failed individual catch-up step does not make the entire `catchupTracker()` call fail; the display box retains the latest successful result. Failed initialization or recovery leaves the preceding prediction and size isolated and does not expose partial recovery state.

After ten consecutive source-image initialization failures, the tracker clears the prediction and accepted size. The next detection request therefore starts without a prediction-derived region of interest, allowing full-image reacquisition instead of reusing a repeatedly failing crop.

### 4.3. Initialized: tracking and jump checks

Each frame first calls `NanoDcfTracker::update()` and builds a provisional candidate. With DCF disabled, the candidate comes from the copied center filter described in section 3. With DCF enabled, the candidate is the existing DCF/NanoTrack fusion result. A candidate must differ from both the pre-update prediction and the previous display box to count as a jump. A difference qualifies when center distance exceeds `max_position_jump` pixels or either side-length ratio falls outside `[1/max_size_jump_ratio, max_size_jump_ratio]`.

An isolated jump retains the old display box and discards the provisional center-filter copy and candidate size. A later prediction therefore starts from the preceding accepted state. When consecutive jumps reach `jump_tolerance`, clear tracker initialization and boxes, then return early with `consumed=false`. This path does not additionally set `TargetLost`.

A normal measurement commits the provisional center filter and accepted size, then updates the display and previous boxes. A failed tracking update supplies no candidate. State may remain `Tracking`, and output projects the existing accepted motion state to that frame's capture time.

Every `yolo_interval` valid updates, attempt another YOLO request. Prefer the Kalman prediction for ROI; otherwise use the display box. Expand ROI width and height by `roi_scale_factor`, make each at least half the corresponding YOLO input dimension, then constrain it to the image.

### 4.4. Delayed-detection arbitration

Arbitration decides whether a delayed YOLO result confirms tracking or should restart it. Compare the YOLO box with the tracking and prediction boxes saved for the same source frame. Clip boxes to the source image first so comparison uses their visible portions. IoU, intersection over union, is intersection area divided by union area and measures box overlap.

Apply these rules in code order:

| Condition | Behavior |
|---|---|
| Result belongs to an older round | Skip target arbitration. |
| Positive detection lacks a valid source-frame tracking box | Neither confirm nor reanchor; an old display box cannot substitute for an observation. |
| Box differs from both source-frame prediction and tracking boxes, and IoU is below `iou_calibrate_threshold` | Count a YOLO jump. At `jump_tolerance`, attempt catch-up reanchoring. Before that threshold, count an unconfirmed result. |
| Current tracking update failed, or IoU is below `iou_reset_threshold` | Attempt catch-up reanchoring and count an unconfirmed result. |
| IoU exceeds `iou_calibrate_threshold` | Confirm tracking and clear unconfirmed/YOLO-jump counters. Keep the current box without an extra YOLO-based Kalman correction. |
| Remaining intermediate overlap band | Clear unconfirmed/YOLO-jump counters and keep the current tracking result. |
| Detection completed without a target | Clear the YOLO-jump counter and count an unconfirmed result. |

Reanchoring initializes on the detection's source image and catches up to the current frame. Comparison data can still confirm tracking after that image is evicted, but reanchoring requires the image itself. When a jump reaches its acceptance threshold and the source image remains available, the current code clears the unconfirmed counter even if initialization fails. Without that image, it increments the counter. The low-IoU/current-tracking-failure branch increments the counter regardless of recovery success.

### 4.5. Loss, timeout, and state values

At `lost_max_count` unconfirmed results, clear initialization and boxes and set `TargetLost`. Unconfirmed results include no target, low-IoU reinitialization, and jumps not yet accepted.

While initialized, more than `lost_max_count * yolo_interval * 3` consecutive updates without reading a detection result also clear initialization and boxes. The default product is `60`, so the 61st such update triggers timeout. Any read result resets this counter, including no-target results, missing-comparison results, and older-round results. This timeout has no result-age threshold and does not additionally set `TargetLost`.

| State | Value | Typical trigger |
|---|---|---|
| `Detecting` | 0 | Uninitialized detection branch. |
| `TargetFound` | 1 | Successful source-image initialization and catch-up. |
| `Tracking` | 2 | Initialized branch, including prediction and brief tracking failures. |
| `TargetLost` | 3 | YOLO unconfirmed counter reaches its limit. |

State values alone do not establish box validity. Repeated jumps and no-result timeout may clear internal initialization before the next update enters `Detecting`.

## 5. Capture-time box output

`CenterKalmanFilter` state is `[cx, cy, vx, vy]`; measurements are `[cx, cy]`. It estimates position and velocity in delivered-image pixels and has no focal-length or camera-orientation input. The last accepted width and height are held separately. A predicted center of `(320, 240)` with size `(80, 40)` becomes the top-left rectangle `(280, 220, 80, 40)`.

Successful initialization or reanchoring seeds a new motion state from the source detection and successful catch-up measurements. Ordinary tracking updates commit only after arbitration. YOLO confirmation alone performs no extra correction. The final observation is projected to the current frame's capture time, not to wall-clock processing time.

`reanchored` is therefore the tracker initialization or recovery signal, not ordinary YOLO confirmation. It lets the first valid publishable box use `Detection2D.id="reanchored"`. Invalid and no-target boxes keep both `frame_id` and `id` empty and do not consume a pending marker. A new round clears the marker and all predictor state.

`display_box` is an integer display box. `prediction_box` is the integer capture-time prediction used for search and comparison. `observation_box` retains the floating-point capture-time prediction and clips it to the delivered input image. Internal filter state is not clipped to image boundaries, so an edge target can return naturally when its measured center re-enters the image.

## 6. C++ parameter defaults

These values come from `TrackerSettings`. The ROS node, YAML, and launch settings may override them. The platform assembly layer interprets model paths.

| Parameter | Default | Current meaning |
|---|---|---|
| `yolo_engine_path` | `drone_int8.engine` | Retained YOLO model-path field. RK3576 model-path configuration selects a `.rknn` file. |
| `nanotrack_backbone_path` | `nanotrackv3_backbone_int8.engine` | Retained Backbone model-path field. |
| `nanotrack_head_path` | `nanotrack_head_int8.engine` | Retained Head model-path field. |
| `target_class_id` | `0` | Detect only this exact class. |
| `yolo_conf_threshold` | `0.4` | Confidence threshold for whole-image and tile detection. |
| `yolo_nms_threshold` | `0.4` | NMS overlap threshold. |
| `yolo_recall_relax_ratio` | `1.0` | ROI threshold multiplier; no relaxation by default. |
| `yolo_interval` | `4` | Tracking-branch request interval in valid updates. |
| `iou_reset_threshold` | `0.4` | Attempt reanchoring below this overlap. |
| `iou_calibrate_threshold` | `0.8` | Confirm tracking above this overlap; confirmation keeps the tracking box. |
| `max_position_jump` | `150.0` | Center jump-distance threshold in pixels. |
| `max_size_jump_ratio` | `2.0` | Jump-ratio threshold applied separately to width and height. |
| `max_box_area_ratio` | `0.8` | Maximum width and height ratios relative to the detection region. |
| `lost_max_count` | `5` | Consecutive unconfirmed-result limit. |
| `roi_scale_factor` | `2.0` | Tracking-stage ROI expansion factor. |
| `frame_buffer_size` | `30` | Recovery image-cache capacity in frames. |
| `jump_tolerance` | `3` | Count threshold for tracking-jump reset and YOLO-jump acceptance. |
| `enable_dcf` | `true` | Enable the grayscale DCF center; disabling it selects the center filter. |
| `dcf_max_div_factor` | `0.5` | Center-deviation threshold as a multiple of mean target side length. |
| `kf_r_pos` | `4.0` | Center measurement-noise variance in square pixels. |
| `kf_q_a` | `5e4` | Acceleration process-noise parameter for center motion. |

The `dcf` substructure comes from `GrayscaleDCF::Params`: `model_sz=96`, `pad=1.0`, `sigma_factor=0.1`, `learning_rate=0.01`, `psr_thresh=5.0`, `lambda_reg=1e-4`, `fixed_template=true`, and `eps=1e-5`. By default, the template learns at initialization or reanchoring. Tracking-time updates at the configured learning rate occur only when fixed-template mode is disabled.

NanoTrack constants come from `nano_tracker.h`: `score_size=15`, `min_wh=5`, `template_size=127`, `instance_size=255`, `window_influence=0.455`, `track_lr=0.348`, `track_penalty_k=0.138`, and `stride=16`. They are not adjustable `TrackerSettings` parameters.

## 7. Source and verification entry points

- [hybrid_tracker.cpp](../../src/hybrid_tracker/hybrid_tracker.cpp): branches, catch-up, jumps, arbitration, and output.
- [yolo_detector.cpp](../../src/hybrid_tracker/yolo_detector.cpp): request replacement, result snapshots, detection cascade, and postprocessing.
- [nano_tracker.cpp](../../src/hybrid_tracker/nano_tracker.cpp) and [dcf_tracker.cpp](../../src/hybrid_tracker/dcf_tracker.cpp): neural-network tracking and center fusion.
- [drone_tracker_node.cpp](../../src/drone_tracker_node.cpp): capture-time ROS box publication and round control.

Algorithm tests live in [src/hybrid_tracker/tests/](../../src/hybrid_tracker/tests/). They cover model and preprocessing contracts, recovery, both DCF modes, diagnostic arbitration, jump handling, dropouts, and fresh rounds. See [AGENTS.md](../../AGENTS.md) for build and hardware-verification boundaries. This document describes code behavior; it does not establish real-model, camera, HDMI, sustained-load, or flight acceptance.
