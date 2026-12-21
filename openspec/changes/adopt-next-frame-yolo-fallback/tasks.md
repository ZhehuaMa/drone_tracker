# Tasks

Start after approval. Use the [behavior scenarios](specs/detection-tracking-arbitration/spec.md) and [design](design.md). Treat commit `58433700c82cff1104f6c004c6a7da7788197464` as a reference for selective reuse. Exclude experimental proposals and immediate template reset.

## 1. Limit detector work to one search

- [x] 1.1 Specify one search per frame in `src/hybrid_tracker/tests/preprocess_contract_test.cpp`. Replace tile expectations there and in `test_main.cpp`. Check the region of interest (ROI) crop, relaxed threshold, target class, best score and full-image threshold using recorded mock calls.
- [x] 1.2 Remove tiled and same-frame retries in `src/hybrid_tracker/yolo_detector.cpp` and `yolo_detector.h`. Verify the mock records only one search for crop hits, misses and inputs without a crop.
- [x] 1.3 Reserve one newer full image after a completed crop miss in the detector worker. Verify pickup consumes the reservation once and preparation failures, execution errors and full-image misses create none.
- [x] 1.4 Exercise replacement and cleanup in `preprocess_contract_test.cpp`. Verify the newest queued frame supplies matching pixels, timestamp and source data. Check duplicates, stop during execution, partial initialization failure and round restart for stale fallback or retained image access.
- [x] 1.5 Document single searches and image ownership in `src/platform/README.md` and `src/hybrid_tracker/preprocess/image_preprocessor.h`. Check `src/diagnostics/README.md` describes region 0 and full image 1, with tile 2 reserved for historical records.

## 2. Preserve ordinary tracking intervals

- [x] 2.1 Cover the extra opportunity in `src/hybrid_tracker/tests/diagnostic_tracker_test.cpp`. Verify a crop miss at 100 permits full image 101 and regular 104. Verify a queued replacement at 104 consumes fallback without duplicate submission.
- [x] 2.2 Offer the next eligible newer input in `src/hybrid_tracker/hybrid_tracker.cpp` when fallback lacks queued work. Verify rejection preserves the opportunity and ordinary off-interval reads still skip submission. Confirm one result read precedes submission and saved-result handling follows it.
- [x] 2.3 Prove live and Offline parity with node configuration tests alongside `src/tests/ros_video_test.cpp` and `src/offline/tests/core_test.cpp`. Check resolved `tracker.yolo_interval` defaults to 4 and accepts 2. Confirm acquisition offers every update and no-result timeout occurs at 61 or 31 updates respectively with loss limit 5.
- [x] 2.4 Explain processed-update units and the fallback exception in `parameters/README.md`. Compare against node defaults, production camera and shared video templates, and launch settings. Confirm explicit values including balloon interval 3 remain intact.

## 3. Integration acceptance

- [x] 3.1 Run the tracker concurrency and diagnostic suites under repeated replacement and round changes. Check unread results survive races, each saved result is handled once, and tracking loss and template recovery retain existing rules.
- [x] 3.2 Verify the RK3576 build and live camera path under the deployment guide. Record revision, build commands and statuses, board inventory, device permissions, model and input identities, and system runtime version and checksum against the pinned SDK. Confirm acquisition, tracking, fallback and clean stop in stage traces.
- [x] 3.3 Replay the six Firefly clips serially with matched inputs and models per `docs/testing/offline-evaluation.md`. Compare base and adoption at 4 and check override 2. Report per-clip and pooled coverage, false tracks, skips, overlap success and scheduled-frame-to-ROS-publication timing. Include sample counts and missing checks. Investigate regressions on 1547 and 1636 without treating single-run percentages as pass thresholds.
