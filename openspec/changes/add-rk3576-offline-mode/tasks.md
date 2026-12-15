# Tasks

All tasks below are implementation work for a later apply request. This proposal does not implement them. Follow [Design](./design.md), [Runner requirements](./specs/rk3576-offline-runner/spec.md), and [Evaluation requirements](./specs/rk3576-offline-evaluation/spec.md). Keep tests/tracking_regression/ and its interfaces unchanged.

## 1. Shared configuration and mode dispatch

- [x] 1.1 Select Online or Offline before hardware initialization in src/drone_tracker_main.cpp and shared parameter declarations. Completion: execution.mode defaults to Online and Offline dispatch uses the production ROS-node library without an alternate algorithm configuration.
- [x] 1.2 Preserve the normal model and observation parameter authority in src/offline/config.*. Completion: model paths, geometry, publish_prediction, LOS filtering, and visualized_result resolve from existing fields; the run snapshot identifies every loaded model hash and inactive hardware-only setting.
- [x] 1.3 Reject invalid Offline requests in configuration tests outside tests/tracking_regression/. Cover unknown/duplicate keys, wrong types, conflicting clock settings, invalid paths, existing destinations, and an Online request whose dormant Offline inputs do not exist.
- [x] 1.4 Document mode switching and shared model replacement in parameters/README.md, the affected RK3576 parameter templates, and launch/ descriptions. Completion: examples use one shared parameter format and no regression request or model bundle.

## 2. Run contract and complete input preparation

- [x] 2.1 Define version-one execution record schemas under src/offline/schema/ for the run manifest, preparation, frame map, replay events, publication index, and completion. Completion: each record describes its clock units, identity fields, mandatory evidence, and incomplete state.
- [x] 2.2 Prepare the complete immutable video cache in src/offline/video_cache.* using FFmpeg. Completion: supported eight-bit MJPEG, H.264, and FFV1 inputs retain every frame's original dimensions, luminance, presentation time, pixel identity, and verified ending boundary before playback.
- [x] 2.3 Load and validate selected recorded ROS streams in src/offline/message_source.*. Completion: SQLite3 and split bags provide typed IMU, odometry, and Header-trigger messages with explicit timestamp-field rules and stable source identities; unsupported selected types fail before playback.
- [x] 2.4 Resolve original video/message alignment and checked timestamp rebasing in src/offline/clock.*. Completion: the runner preserves original times, S0/E0/M0 mapping, source offsets, first-frame offset, and separate bag indexing times without guessing from frame rate or filenames.
- [x] 2.5 Verify preparation and clock behavior with focused input tests. Cover grayscale/luminance identity, nonzero first time, irregular intervals, dimensions changing, duplicate times, conversion collisions/overflow, missing alignment, malformed messages, source mutation, and allocation failure with no timed supply.
- [x] 2.6 Explain preparation inputs and memory requirements in docs/operations/RK3576_OFFLINE.md. Completion: the guide includes one video-to-IMU alignment example, the entire-cache requirement, and visible failure behavior without truncation or streaming fallback.

## 3. Independent playback and real ROS input delivery

- [x] 3.1 Supply the frozen frame/message schedule in src/offline/playback.* independently of tracker update duration. Completion: original-speed deadlines, stable equal-time ordering, wakeable cancellation, planned/actual supply, and lateness records use the same monotonic origin.
- [x] 3.2 Adapt cached frames through the production factory boundary in src/offline/frame_source.*. Completion: timed supply retains genuine RK3576 Gray8 storage without full-image copies, one producer and one consumer retain queue/latest-frame behavior, and each input has a recorded disposition.
- [x] 3.3 Replay auxiliary messages through typed ROS publishers in src/offline/ros_adapters.*. Completion: declared topic names/types/remappings and compatible delivery policies reach production subscriptions without friend access or direct callback injection.
- [x] 3.4 Enforce input readiness and control authority in the Offline controller and optional ROS orchestration observers. Completion: required initial state is acknowledged through normal callbacks, recorded and automatic triggers cannot conflict, and OFF/ON changes rounds without rewinding the clip.
- [x] 3.5 Verify timed input and ownership with source/concurrency tests. Cover a 388 ms blocked consumer, queue-full rejection versus latest-frame skipping, inactive periods, recorded OFF/ON, parked-start cancellation, repeated stop, and retained frames/read views surviving source cleanup.
- [x] 3.6 Verify actual input transport in a native ROS integration test under src/offline/tests/. Completion: recorded IMU payloads and rebased times pass through production subscribers, trigger controls use ROS, required publishers are ready, and conflicting/live publishers are rejected.
- [x] 3.7 Document supplier, source-gate, ROS executor, tracking-worker, and detector ownership in src/offline/README.md. Completion: initialization, active playback, per-round stop, and final cleanup each identify the resource owner and join/release condition.

## 4. Default diagnostics and complete output recording

- [x] 4.1 Start and identify an owned current-run diagnostic worker in src/offline/diagnostics.*. Completion: basic is the Offline default, detail remains selectable, off is rejected for this entry, startup requires a matching protocol handshake, and Online defaults are preserved.
- [x] 4.2 Capture authoritative publication messages and outcomes through optional hooks in src/drone_tracker_node.* and its status-publisher helper. Completion: bbox, LOS, state, status text, and enabled images retain their real payloads and independent call results without changing public message semantics.
- [x] 4.3 Write complete Offline outputs in src/offline/output_recorder.*. Completion: a bounded asynchronous writer accounts for all offered/accepted/written/unwritten messages, including in-flight work, without intentional sampling or publication-time disk waits; mandatory capture is independent of Online need_save and bag.* sampling.
- [x] 4.4 Verify diagnostic and output failures in focused recorder tests. Cover unavailable worker, handshake mismatch, event loss, one-topic publication failure, enabled-image accounting, disabled-image absence, queue overflow, disk/open/flush/close failure, and output-count readback.
- [x] 4.5 Document output coverage and evidence limits in docs/operations/RK3576_OFFLINE.md. Completion: the guide distinguishes successful publication, captured attempt payload, subscriber delivery, storage completion, and why the sampled Online recorder is not the Offline completeness policy.

## 5. Controller finalization and execution evidence

- [x] 5.1 Orchestrate preparation, model loading, readiness, release, and clip completion in src/offline/runner.*. Completion: models and all cached frames are ready before the clock starts, process state progresses through preparing/running/final, and labels never enter execution.
- [x] 5.2 Finalize outputs, diagnostics, and resource ownership in the Offline controller. Completion: EOF/cancellation/failure stops the owned supplier and production accesses, drains writer work, synchronizes owned diagnostics, and never creates a fictitious final frame.
- [x] 5.3 Retain complete immutable execution evidence in src/offline/run_manifest.*. Completion: configuration snapshots, identities, clock mapping, all frame dispositions, publication linkage, file hashes, ending reason, actual process statuses, and incomplete evidence are represented in the version-one directory.
- [x] 5.4 Enforce finite preparation and cleanup budgets and documented exit codes in the Offline entry. Completion: timeouts preserve their original reason, complete EOF returns 0, configuration errors return 2, ordinary/incomplete failures return 1, and handled interruption returns 130.
- [x] 5.5 Verify partial initialization and shutdown across components with integration tests. Cover cache-ready/model failure, ready-but-parked supplier cancellation, in-flight detection at EOF, late ROS callbacks, final OFF notifications, diagnostic finalization failure, and forced termination without fabricated completion.
- [x] 5.6 Document complete and incomplete run directories in src/offline/README.md and the Offline operations guide. Completion: each proposed artifact has a field/clock/ownership description and an example final reason.

## 6. Single-run evaluator and integrity reader

- [x] 6.1 Accept one immutable run and optional analysis settings in tools/offline/evaluate.py. Completion: the installed interface rejects extra run directories and model/tracker overrides, creates only a new evaluation directory, and has no baseline, cohort, comparison, or cross-run threshold interface.
- [x] 6.2 Read and validate execution evidence in tools/offline/records.py and tools/offline/integrity.py. Completion: supported versions, hashes, closed bag inventory, raw diagnostic CRC/sequence/commit/end evidence, exact identities, event pairs, and frame/output conservation produce an explicit integrity report.
- [x] 6.3 Normalize source, request, update, observation, and publication relationships in tools/offline/events.py. Completion: the reader preserves exact floating observations, original numeric event fields, source/reference times, round boundaries, and independent bbox/LOS call outcomes.
- [x] 6.4 Verify evaluator isolation and evidence failure handling with tests under tools/offline/tests/. Cover relocated run paths with unavailable original models/media, unknown versions, altered files, duplicate identities, missing event pairs, partial tails, and read-only run protection.
- [x] 6.5 Document the single-run interface and supported record versions in docs/testing/offline-evaluation.md. Completion: examples recalculate one run without NPU/model access and show incomplete metrics without implying a cross-run verdict.

## 7. Operational metrics and publication latency

- [x] 7.1 Calculate continuity and observation metrics in tools/offline/metrics.py. Completion: counts/ratios, invalid spans, publication gaps, initial no-output duration, LOS validity, suppression, and separately excluded OFF notifications follow the design populations.
- [x] 7.2 Calculate internal execution, request, and recovery metrics in tools/offline/metrics.py. Completion: exact event joins produce update/detector timing, inference counts, queue waits, result disposition, clear reasons, initialization, catch-up work, and unrecovered lower bounds without double-counting nested work.
- [x] 7.3 Calculate source-to-publication, supply-to-publication, and observation-reference lag in tools/offline/metrics.py. Completion: each uses the recorded monotonic mapping and successful per-topic publication completion; subscriber receipt and bag-write times are never substituted.
- [x] 7.4 Calculate preparation, supply, and frame-disposition metrics with versioned window/statistic descriptors. Completion: input populations, recorded memory, actual throughput, nearest-rank percentiles, no-event values, incomplete evidence, and window truncation remain distinct.
- [x] 7.5 Verify operational formulas with deterministic evidence fixtures. Cover 80/70/60 ms latency examples, a call crossing a window end, zero versus missing events, replaced unstarted requests, 24/22/2 catch-up accounting, failed topic calls, and exact tail-frame conservation.
- [x] 7.6 Document metric names, units, populations, clocks, and unavailable reasons in docs/testing/offline-evaluation.md. Completion: readers can reproduce the formulas from recorded examples without relying on the regression suite documentation.

## 8. Ground-truth scoring and size-aware interpolation

- [x] 8.1 Validate optional labels in tools/offline/labels.py. Completion: the source checksum, frame order/time, dimensions, target identity, explicit absence, and inclusive box geometry map exactly to the saved input clip.
- [x] 8.2 Score capture-time results in tools/offline/scoring.py. Completion: one row per active source frame distinguishes skips/suppression/invalid/misplaced/missing evidence and calculates coverage, both IoU cutoffs, placement, center error, false tracks, acquisition/reacquisition, and visible miss intervals.
- [x] 8.3 Interpolate ground truth for predicted references in tools/offline/interpolation.py. Completion: policy version 1 interpolates all four continuous edges, including width and height changes, only between adjacent valid labels; exact times, two-absent intervals, mixed visibility, cuts, identity changes, and range limits follow the specification.
- [x] 8.4 Keep predicted-observation populations separate in tools/offline/scoring.py. Completion: every actual observation retains its reference, bounding labels, weight, policy version, and exact/interpolated/unscorable outcome; no output is synthesized and capture-time metrics without evidence remain unavailable.
- [x] 8.5 Verify geometry, denominators, and interpolation with focused scoring tests. Cover one-pixel boxes, floating edges, independent width/height/aspect changes, inclusive cutoff boundaries, 100/80/60 frame counts, no-absent intervals, label gaps, visibility transitions, no extrapolation, and delayed publication with the correct reference label.
- [x] 8.6 Document label input, prediction populations, and interpolation assumptions in docs/testing/offline-evaluation.md. Completion: the 1.000/1.020/1.040-second example yields a 50 by 60 box and explains every unscorable condition.

## 9. Reports and installed capability

- [x] 9.1 Produce reproducible reports in tools/offline/report.py. Completion: metrics.json, integrity.json, analysis identity, frame/observation CSV files, and an English report retain versions, units, windows, counts, unavailable reasons, and interpolation coverage for one run.
- [x] 9.2 Verify report determinism and destination protection with evaluator integration tests. Completion: re-evaluating the same evidence/settings yields equal metric content in a new directory, preserves the input run, and rejects an existing destination or cross-run arguments.
- [x] 9.3 Install runner/evaluator modules and focused checks through CMakeLists.txt and new module build rules. Completion: the feature is available outside DRONE_TRACKER_BUILD_TESTS, the evaluator has no NPU or regression imports, and each platform discovers only its own hardware SDK.
- [x] 9.4 Publish discoverable usage documentation through README.md, docs/README.md, parameters/README.md, and docs/architecture/RK3576_REFACTORING_PLAN.md. Completion: links reach the Offline operations and evaluation guides and accurately distinguish preparation, playback, publication timing, and single-run scoring.

## 10. Integrated validation and review

- [x] 10.1 Validate the implemented runner and evaluator with the supported build/SDK workflow. Record source revision, commands, exit statuses, native-versus-target execution, and platform dependency checks; existing Online and regression checks retain their files and interfaces.
- [x] 10.2 Validate real ROS input transport, production pipeline reuse, complete output accounting, diagnostics, EOF, and cancellation on the selected RK3576 board. Record board/OS/kernel/toolchain, memory/storage/topology, deployment identity and permissions, source/build/model/input hashes, and actual commands/statuses.
- [x] 10.3 Verify the board system librknnrt.so independently of rknn_server. Record its resolved path, version, SHA-256, driver identity, and comparison with dockerfiles/Dockerfile.rk3576-humble-amd64; do not change system Runtime to make the test pass.
- [x] 10.4 Validate saved-run evaluation off the board with known labels and both capture-time and predicted observations. Completion: expected metrics, width/height interpolation, completeness failures, no model/NPU dependency, and absence of cross-run comparison are demonstrated with retained evidence.
- [x] 10.5 Verify all implementation changes against proposal, design, and both capability specifications. Completion: the retained verification record lists passed/unrun checks and limitations, the regression suite is unmodified, and openspec validate add-rk3576-offline-mode --strict exits 0.

## Workflow follow-up

- Review and approve the planning artifacts before altering externally observable behavior.
- Begin implementation only after a separate apply request.
- Synchronize specifications or archive only after implementation and validation have been reviewed. Preserve unfinished hardware checks and retained evidence explicitly.
