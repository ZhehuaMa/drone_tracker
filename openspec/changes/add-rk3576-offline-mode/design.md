# Design

## Context

A recording cannot currently use the ordinary camera configuration to run the complete ROS pipeline and then obtain metrics from a separate evaluation step. The intended outcome is one normal configuration, a recorded execution with complete evidence, and an evaluator that calculates metrics for that execution only. See [Proposal](./proposal.md), [Runner requirements](./specs/rk3576-offline-runner/spec.md), and [Evaluation requirements](./specs/rk3576-offline-evaluation/spec.md).

The following implementation observations were checked at source revision d14e56d897008efb66a1daa7fb9bc67751bcc32e:

| Existing boundary | Observed behavior and consequence |
|---|---|
| src/drone_tracker_main.cpp and src/drone_tracker_node.* | Production ROS orchestration is a reusable library with an injectable platform factory. This is the execution boundary to extend. |
| src/drone_tracker_node.cpp:890 | RK3576 rejects use_sim_time=true and use_history_timestamp=true. Offline can keep this contract by rebasing inputs. |
| src/platform/rk3576/host_frame.h | retainGrayFrame retains owned, immutable grayscale pixels without a complete image copy. It is suitable for a prepared cache. |
| tests/tracking_regression/main.cpp:15 and :217 | Regression injects gimbal data through a private callback and constructs parameters from frozen algorithm.yaml. Those interfaces do not implement the proposed ROS replay or shared configuration. |
| tests/tracking_regression/realtime_source.cpp | Full video preparation, independent scheduling, and source bookkeeping are useful references. Offline must not import this test-only source. |
| src/drone_tracker_node.cpp:1693 | Published floating-point bbox and line-of-sight observations already have exact payload events and separate publication outcomes. Line of sight, or LOS, means the camera-to-target direction. |
| src/recording/config.h and src/recording/topic_catalog.h | The Online session recorder intentionally samples some inputs and images. It cannot be the mandatory complete Offline output recorder without a separate policy. |
| tests/tracking_regression/metrics.py and tracking_scores.py | Operational formulas and capture-time scoring exist. They depend on regression evidence and do not provide a general Offline evaluator. |

Related specifications remain constraints, not migration targets: camera-intrinsics, target-observations, rk3576-ros-video, rk3576-video-frame-source, and rk3576-session-topic-recording. In particular, ordinary video remains MJPEG-only and Online recording remains sampled. Broader preparation support belongs to the new Offline input adapter. The active ground-truth regression change remains separate.

## Goals / Non-Goals

**Goals:**

- Keep configuration and algorithm responsibilities shared while changing input and evidence wiring.
- Make preparation cost, playback behavior, publication latency, and scoring independently inspectable.
- Preserve complete source-frame identities even when production tracking skips inputs.
- Support prediction scoring with explicit ground-truth interpolation in the first evaluator version.
- Produce a versioned run directory that can be evaluated without the board, model weights, or original input paths remaining accessible.

**Non-Goals:**

- Changing detection/tracking arbitration, model tensor contracts, public message semantics, or the four algorithm states.
- Converting the regression suite into Offline mode, editing its files, or extracting its modules through a suite refactor.
- Comparing executions, running cohorts, freezing baselines, applying cross-run thresholds, or declaring model improvements.
- Simulated ROS time, arbitrary playback-speed controls, network inputs, hardware decoding during playback, physical HDMI validation, or automatic deployment.
- Reconstructing sensor messages that were never recorded, estimating synchronization from filenames, or using labels as pipeline inputs.

## Decisions

### 1. Extend the normal configuration and dispatch at the production entry

**Choice:** Add execution.mode with values Online and Offline, defaulting to Online. The existing executable selects execution wiring before constructing hardware resources. Put runner components in src/offline/ and the evaluator in tools/offline/. Offline constructs the same DroneTrackerNode library with a cached source through its existing factory boundary. Its frame builder and model components still come from the production RK3576 factory.

Keep tracker.*, camera.*, the physical calibration inputs, publish_prediction, los.rate_filter_tau, and visualized_result in their existing locations. A replacement model changes tracker.yolo_engine or the other normal model paths. The runner snapshots those resolved values and hashes the actual loaded files. Recorded session model identities are provenance only.

The shared ROS file gains an offline namespace. The following is an illustrative extension, not a complete runnable model configuration:

```yaml
drone_tracker_node:
  ros__parameters:
    execution.mode: Offline
    tracker.yolo_engine: /models/detector.rknn
    tracker.nano_template_backbone: /models/template.rknn
    tracker.nano_search_backbone: /models/search.rknn
    tracker.nano_head: /models/head.rknn
    publish_prediction: false
    use_sim_time: false
    use_history_timestamp: false
    offline:
      video: recordings/clip.mp4
      bags: [recordings/sensors]
      input_topics: [/fpv/gimbal, /mavros/imu/data]
      required_topics: [/fpv/gimbal]
      source_origin_ns: 1700000000000000000
      video_time_offset_ns: 0
      control_source: automatic
      output_directory: runs/offline-001
      preparation_timeout_s: 300
      cleanup_timeout_s: 30
```

source_origin_ns is the original recording time corresponding to playback zero. video_time_offset_ns locates the video's zero presentation time relative to that origin. Proven recording metadata can supply these values; conflicting metadata and explicit values fail rather than establishing two authorities. Offline paths resolve relative to the shared file. Existing model-path resolution remains unchanged: absolute paths are direct and relative model paths use the installed models directory.

Declare Offline parameters in the shared loader, but validate input existence only in Offline. Existing Online files need no new fields. Diagnose unknown Offline keys, duplicate mappings, invalid types, path overlap, and contradictory clock settings before loading models. Save the original file and a resolved immutable snapshot.

**Why:** Users can switch inputs and replace models through the configuration they already maintain.

**Rejected alternative:** Regression request files, frozen recording parameters, or a separate Offline model bundle would create another authority for the same algorithm settings.

**Consequence:** Mode handling and optional observer hooks change ROS orchestration. The tracking algorithm and hardware factory remain unaware of evaluation. Camera capture and original-camera encoding settings have no device effect in Offline. Physical display is outside the Offline workload and is identified as inactive in the effective execution profile. Shared observation and image-generation settings are honored rather than silently rewritten.

### 2. Prepare all video pixels and typed messages before establishing playback

**Choice:** Use FFmpeg in the preparation component to read the local clip in presentation order and cache every selected image as Gray8, one byte of luminance per pixel. First-version decoder acceptance covers installed MJPEG, H.264, and FFV1 decoders with eight-bit grayscale or supported planar luminance output. Unsupported codecs, pixel formats, changing dimensions, or missing/non-increasing times fail explicitly. Preserve original decoded luminance without resizing, range expansion, or a color round trip.

Index the entire source frame map, including the verified final-frame boundary. Do not infer times or the end from average frame rate. Hash source inputs and cached luminance; recheck input identities after preparation. The cache has no silent fixed-size truncation, streaming fallback, or frame substitution.

Read selected ROS bag streams and validate their message types and timestamps before playback. Version one uses ROS 2 SQLite3 bags, including split files through their metadata. The adapter registry initially supports sensor_msgs/msg/Imu, nav_msgs/msg/Odometry, and std_msgs/msg/Header triggers. Other types require an explicit supported adapter, not generic blind timestamp rewriting.

Record preparation wall time, decoded/verified frame counts, retained pixel bytes, process resident and peak memory, and system available memory. Release decoder contexts and workers before timed playback. For scale, 1,200 grayscale frames at 1920 by 1200 retain 2,764,800,000 pixel bytes, plus other process memory.

**Why:** Decoding cannot depress the timed supply rate or change the workload while tracking is measured.

**Rejected alternative:** Streaming decoding, compressed-packet caching alone, and borrowing the regression fixture preparation command would not satisfy the complete decoded cache or independent product interface.

**Consequence:** Large clips can fail preparation for lack of memory. Such failure preserves a failed preparation record and produces no timed supply. The user must select an appropriate clip explicitly.

### 3. Use a single clock mapping and retain original time evidence

**Choice:** Use original-speed playback. Let S0 be the original recording origin, E0 the new system-clock origin, and M0 the corresponding monotonic origin. A monotonic clock measures elapsed time without calendar-clock adjustments. For an original absolute sample time s:

```text
relative time r       = s - S0
replayed stamp       = E0 + r
scheduled supply     = M0 + r
original reference   = S0 + (published reference - E0)
```

All formulas use integer nanoseconds with checked conversions for the existing microsecond frame interface. Preserve rational video presentation ticks and their conversion rules. Do not obtain new stamps from now() independently for each sample. Record the paired clock samples and clock-offset observations; a detected system-clock jump that invalidates the mapping makes timing evidence incomplete.

For example, an original IMU at S0+95 ms and frame at S0+100 ms retain that 5 ms separation after rebasing. A source frame's scheduled time never moves because tracking or the supplier runs late.

Each typed adapter declares the absolute-time fields it changes. IMU and odometry rebase header.stamp; a std_msgs/msg/Header trigger rebases stamp. Preserve durations and all other fields. Headerless support, when added through a declared adapter, schedules from bag indexing time without inventing a payload stamp. Invalid required stamps fail preflight. Do not rewrite arbitrary nested time values by field-name guessing.

Use source header time as the selected schedule for supported stamped messages. Retain bag indexing time separately. This preserves recorded sample timing; it does not claim to reconstruct original network arrival delay, because the current recorder can index bags by source time. Video-to-bag alignment must come from actual metadata or explicit offsets.

**Why:** The production node can retain use_sim_time=false and use_history_timestamp=false and still use coherent frame and pose times.

**Rejected alternative:** Historical absolute stamps with a current node clock produce stale or ineligible poses. A /clock-based design would require different clock and timer contracts.

**Consequence:** Original and replayed timestamps are both part of the run format. Evaluators reverse the saved mapping rather than comparing historical wall time directly with current publication time.

### 4. Supply inputs independently and use the normal ROS subscribers

**Choice:** One runner-owned playback scheduler uses the frozen frame/message schedule. Video frames enter a cached FrameSource queue; auxiliary messages use typed ROS publishers. Preserve production topic names, types, remappings, and compatible QoS, the queue depth and delivery policy for ROS messages. Start in an isolated domain and reject conflicting input publishers or selected historical output topics.

The default cached-frame queue capacity is 32 references, matching the existing regression input workload. Its one producer rejects the arriving frame when full; the production consumer drains accepted old frames to choose the latest. This does not imply that hardware capture has the same buffer capacity. Save this workload setting in the run manifest. Timed construction uses retainGrayFrame and never allocates or copies an entire image.

Before release, required subscribers and initial conditions must be ready. A required gimbal stream supplies its latest actual sample at or before S0 as a marked initial snapshot; no future sample or synthetic orientation is used. Readiness acknowledges actual production input handling through an optional orchestration observer, not a direct call to imu_callback. A future release barrier can allow this handshake to complete before M0. Failure to meet the armed barrier fails startup instead of silently changing the schedule.

Equal-time ordering is stable and recorded: initial snapshots first, then controls and auxiliary samples in declared bag order, then frames. Only initial state at or before S0 can be seeded before playback; future samples remain scheduled.

control_source defaults to automatic: publish ON through /fpv/tracker_trigger after readiness, and reject selecting an archived trigger stream at the same time. With control_source=recorded, replay the selected Header stream and do not synthesize conflicting commands. The overall clip timeline continues during OFF intervals. A source proxy opens admission on ON and closes/clears that round's queue on OFF without owning or rewinding the overall supplier. Inactive frames are recorded explicitly. New rounds reuse the production model cleanup and reset behavior.

**Why:** This exercises input transport and callback scheduling while retaining the real asynchronous tracking workload.

**Rejected alternative:** Regression friend access bypasses ROS. Sequentially waiting for each update or restarting the video timeline on every recorded ON changes the recorded workload.

**Consequence:** Input publication itself can be late; planned time, actual attempt/completion, and known delivery state remain distinct. An attempted ROS publication is not proof of downstream receipt. No pose-processing acknowledgment is fabricated for optional topics without production consumers.

### 5. Record current diagnostics and authoritative outputs

**Choice:** The runner owns a per-run rk3576_diagnostic_worker connection and raw output directory. Resolve an omitted Offline diagnostic level to basic; allow detail for extra model-stage timing. An explicit off setting is rejected for this standard evidence-producing Offline entry. Keep Online diagnostic defaults unchanged. Startup requires a successful protocol handshake; record the socket path, worker identity, and process results.

Diagnostics are generated by the new Offline execution. Original Online diagnostic files are not necessary inputs and never replace missing new events. At finalization, retain raw segments, commit/synchronization boundaries, sequence gaps, and normal-ending evidence. An inspector display export is not sufficient interchange data because the evaluator needs complete event identities and fields.

Capture all pipeline-owned outputs: bbox, LOS, tracking state, status text, and tracking debug images when visualized_result enables them. Framework outputs such as /rosout and parameter events are outside this set. Do not generate images simply to record them.

Add optional output-observer integration around production publication attempts. It retains the actual message object, topic, round/update/observation identities where available, call outcome, and source/reference time. A bounded writer queue serializes these messages into outputs/ independently of tracking. Keep failed-attempt payloads with their failure markers; only successful publication outcomes count as publications. An output index associates each bag item with its attempt and result. This is source capture, not a claim about subscriber delivery.

Capture is mandatory regardless of Online need_save, bag rate sampling, or image token limits. The separate Offline sink performs no intentional sampling. Set explicit bounded admission limits and count overflow; never block a publication on disk progress. Retain all admitted work through writer completion, including in-flight payload accounting. If storage cannot keep up, preserve evidence, request orderly stop, and finalize as incomplete. Do not change global Online recorder behavior or QoS to conceal loss.

**Why:** Default diagnostics provide internal timing, while authoritative message capture makes every actual pipeline output accountable.

**Rejected alternative:** The sampled Online recorder can omit images intentionally. A subscriber-only recorder cannot prove it received every publisher message, and source header timestamps cannot supply actual publication endpoints.

**Consequence:** Recording is part of the measured Offline workload. Source capture and diagnostic submission add overhead; reports identify the active policy and do not call it free.

### 6. Make ownership and cleanup explicit

**Choice:** Keep these ownership boundaries:

| Owner | Resources and permitted users | Release condition |
|---|---|---|
| Preparation/controller thread | Input readers, complete immutable cache, source identity map, decoded message schedule | Readers end before playback; cache remains until the supplier is joined and shared frame owners finish |
| Playback scheduler thread | The only timed producer of frame references and replay messages | Stop request wakes its deadline wait; controller joins it |
| Cached source proxy | Round admission gate and queue, used by scheduler and the single production consumer | Gate closes under control synchronization; old-round queue entries are accounted for before clearing |
| Tracking and YOLO workers | Shared frame references and model/device resources | Production finishRound and final destruction wait for accesses before releasing dependencies |
| ROS executor | Production subscriptions and control callbacks | Stop message supply before destroying callback owners |
| Output writer thread | Accepted immutable output messages and bag writer | Seal admission only after final producer callbacks, drain accepted work, close, then join |
| Diagnostic worker process | Shared event transport and raw storage | End business producers first, drain and synchronize, then stop only this owned process |
| Evaluator process | Read-only saved run, optional label data, new report directory | Independent of every execution resource |

Normal flow is:

1. Create a new run directory and write state=preparing.
2. Validate/freeze configuration and input identities; prepare the whole cache and typed message schedule.
3. Start output capture, diagnostic worker, and the production node with its source proxy; load models.
4. Complete ROS/initial-state readiness and arm E0/M0. Write state=running before releasing input.
5. Supply inputs, retain frame dispositions and all output/diagnostic evidence, and honor normal control rounds.
6. At clip end stop timed supply; let the latest accepted tail frame and active processing finish. Do not submit a dummy frame for a pending detector result.
7. End tracking/control as appropriate, join producers safely, drain output and diagnostic writers, and read back closed output counts.
8. Atomically finalize completion.json with termination reason, exit statuses, evidence hashes, and completeness.

Startup exceptions unwind only resources already created. Readiness failure, model failure after cache allocation, cancellation during waits, and repeated stop all follow this ownership table. A device that cannot confirm stopped access retains the existing fatal safety policy; no cache or device memory is forcibly freed beneath it.

Use finite preparation and cleanup budgets from the shared file. Playback is determined by the verified clip duration, not a fixed twenty-second or 120-second timeout. Configuration errors exit 2; ordinary preparation/runtime/incomplete-evidence failures exit 1; normal complete EOF exits 0; handled interruption exits 130. Exact process statuses remain in completion.json. A forced kill has no fabricated normal finalization.

**Why:** Safe finalization is necessary both for resource correctness and meaningful metrics.

**Rejected alternative:** Releasing the cache at EOF, killing a shared production diagnostic service, or treating file presence as completion can invalidate live accesses or evidence.

**Consequence:** Failed runs remain inspectable, but incomplete evidence never becomes an authoritative success merely because the pipeline returned normally.

### 7. Use a versioned runner-to-evaluator data contract

**Choice:** Start the Offline record schema at version 1. Retain immutable execution artifacts separately from evaluation output:

```text
RUN/
  configuration.yaml
  configuration.resolved.json
  run.json
  preparation.json
  frames.jsonl
  replay.jsonl
  publications.jsonl
  outputs/
  diagnostics/
  completion.json
EVALUATION/
  analysis.json
  integrity.json
  metrics.json
  frames.csv
  observations.csv
  report.md
```

JSONL means one JSON record per line. run.json includes source/build identities, executable and model hashes, dependency/runtime/board identities when available, original input hashes, decoded pixel identity, video format and dimensions, topic/type/delivery policy, clock mapping, budgets, and active/inactive execution settings.

frames.jsonl records each stable source frame ID, presentation tick/time base, original capture time when known, original-relative time, rebased frame time, dimensions, and pixel hash. replay.jsonl records planned and actual supply, message source identity, timestamp-field changes, round/admission state, and terminal dispositions. Reconcile each frame exactly once, using diagnostics to distinguish selected, skipped, rejected, inactive, unsupplied, and termination residual outcomes.

publications.jsonl records a stable attempt identity, topic, optional source/update/request and observation identities, reference time, exact payload linkage, monotonic call boundaries, success/failure, and output-writer result. Existing diagnostic identities remain authoritative rather than being renumbered into misleading equality. Preserve original binary diagnostic format/version unchanged.

completion.json accounts for per-topic offered/accepted/written/unwritten counts, diagnostic health, queue losses, normal/incomplete/cancelled state, and final reason. Unknown values are explicit, not successful zeroes. Existing destinations fail; input files and prior runs are never rewritten.

**Why:** Saved evidence must remain usable after model files or machine-local paths disappear.

**Rejected alternative:** Reading the current parameter file again during evaluation or importing regression identity schemas would couple results to mutable external state or the test workflow.

**Consequence:** The evaluator verifies recorded hashes and types, not the existence of old absolute input/model paths. Unknown schema versions are rejected with a clear error.

### 8. Calculate one run's metrics after execution

**Choice:** Provide tools/offline/evaluate.py and an installed rk3576_offline_evaluate entry. Its proposed interface is:

```text
rk3576_offline_evaluate RUN_DIRECTORY --output NEW_EVALUATION_DIRECTORY
rk3576_offline_evaluate RUN_DIRECTORY --output NEW_EVALUATION_DIRECTORY --analysis ANALYSIS.yaml
```

The optional analysis file contains labels, source identity, named windows, and scoring options only. It cannot override models or tracking configuration. Exactly one run is accepted. No reference/candidate inputs, baseline storage, repeated-run aggregation, or cross-run pass/fail options are provided.

The evaluator first verifies the run's records, checksums, diagnostic storage CRCs (checks for damaged records), sequence continuity, identities, lifecycle endings, event pairs, and output counts. It then normalizes complete events without losing numeric types, reasons, or source identities. Run IDs, round IDs, update IDs, request IDs, and observation sequence identify their own entities and are not interchangeable.

Operational metrics follow the established regression formulas where their evidence is equivalent:

| Family | Included measurements |
|---|---|
| Continuity | publication_count, valid_publication_count, invalid_publication_count, valid_publication_ratio, max_invalid_span_ms, max_no_publication_gap_ms, no_output_prefix_ms |
| Publication timing | frame_age_at_publish_ms, input_supply_to_publish_ms, prediction_lag_at_publish_ms; independent bbox and LOS endpoints |
| Observations | LOS publication/validity counts, suppressed observations, and separate OFF notifications |
| Execution | update count/duration/throughput, detector execution count/duration, actual stage/inference counts |
| Requests | accepted/rejected/executed/completed counts, rejection reasons, result reads/overwrites, cancellation/replacement counts, queue wait, and source capture to consumption |
| Recovery | actual clear reasons, completed/uncompleted clear-to-valid recovery, initialization attempts/outcomes/duration, catch-up phase and step attempts/successes/failures/durations, full recovery-update duration |
| Inputs/preparation | planned/supplied/enqueued/rejected/skipped/inactive/unsupplied/residual frames, supply lateness, verified cache size, preparation time, and recorded memory observations |

Runtime windows use actual monotonic event time for calls/publications and scheduled source time for planned inputs. The full window is the recorded clip duration. Calls starting inside a window retain their complete duration even if they finish later. Preserve clipped/unresolved interval flags and unrecovered lower bounds. A count of zero is distinct from no duration samples or incomplete evidence. Default no-label evaluation still calculates operational metrics.

Duration summaries use mean/min/max and nearest-rank P50/P95/P99. Throughput is update starts divided by elapsed window seconds, never the average of reciprocal durations. Do not add nested initialization or catch-up durations again to full update time.

**Why:** Expensive inference is not required to change windows or scoring, and the evaluator's single-run scope stays small.

**Rejected alternative:** Running metrics inside timed supply, invoking the regression controller, or adding comparison/baseline features would expand execution cost or violate the chosen scope.

**Consequence:** English reports, CSV tables, and machine-readable metrics identify analysis version, units, windows, sample counts, availability, and raw evidence. An incomplete run can yield a diagnostic report, but affected authoritative metrics remain unavailable.

### 9. End latency at publication and score at observation reference time

**Choice:** A successful PublishEnd or LosPublishEnd supplies the latency endpoint. For a source offset r, an actual supply time A, publication completion P, and rebased observation reference R:

```text
source-to-publication latency = P - (M0 + r)
supply-to-publication latency = P - A
observation reference lag     = P - (M0 + R - E0)
```

All subtraction is on the recorded monotonic mapping. Failed publication calls are failures, not valid latency samples. Never use subscriber receipt, output-bag index, file-write completion, or only a message header as the endpoint.

For a source frame at 1.000 seconds, a prediction for 1.020 seconds, actual supply at 1.010 seconds, and bbox publication at 1.080 seconds: source latency is 80 ms, supply latency is 70 ms, and reference lag is 60 ms. Accuracy uses ground truth at 1.020 seconds. The LOS call can have a different completion time.

**Why:** Accuracy asks which time the box describes; latency asks when the pipeline completed publication.

**Rejected alternative:** Matching labels to the nearest publication or bag-write time mixes target motion with processing delay.

**Consequence:** Preserve source time, reference time, actual supply, and both publication boundaries in every relevant evidence join.

### 10. Keep capture-time and predicted-observation score populations separate

**Choice:** Optional labels describe the same input clip with zero-based frame_index, source-relative timestamp_seconds, and zero or one target box per frame. An empty ground_truth array means explicit absence. Present entries provide label and bbox_xyxy_inclusive. Analysis settings bind the configured target label and source video checksum; only one target identity is scored. Reject duplicate/missing rows, invalid boxes, mismatched dimensions/times, or conflicting target identities. A verified source-frame map normalizes exported timestamp rounding once.

Capture-time scoring preserves one row per frame during established tracking intervals, with round and window identity. It distinguishes valid output, misplaced box, invalid box, suppressed publication, known skip/rejection/residual, and missing evidence. Inactive frames are reported separately and do not inherit an active round. Each new round starts fresh acquisition accounting.

Calculate:

| Metric | Population and formula |
|---|---|
| visible_box_coverage | Valid boxes on visible source frames / all visible source frames |
| visible_frame_success_iou_50 and _75 | Hits at each inclusive cutoff / all visible source frames, including known misses |
| box_placement_success_iou_50 and _75 | Hits / visible source frames with valid boxes |
| center_error_px | Euclidean center distance for valid boxes on visible frames |
| false_track_rate | Valid boxes on absent source frames / all absent source frames |
| acquisition and reacquisition at each cutoff | Source time from visible onset to first hit; distinguish the initial visible interval and return after labeled absence |
| longest visible miss at each cutoff | Source-time length of a visible interval without a correct box |

IoU, intersection over union, is overlap area divided by union area. Preserve inclusive input geometry by converting [x1,y1,x2,y2] to continuous edges [x1,y1,x2+1,y2+1]. A one-pixel annotation then has area one. Do not round floating output geometry.

Predicted-observation rows are actual successful frame publications at later reference times. Calculate their supported placement/IoU/center-error and false-track measurements over explicitly named scorable observation populations. Retain total, scorable, unresolved, absent, exact-label, and interpolated counts. Do not name these all-frame success or coverage. If no capture-time output geometry exists, capture-time accuracy remains unavailable rather than being reconstructed from integer display boxes or a later prediction.

**Why:** Keeping skipped source frames in the capture-time denominator prevents better-looking scores obtained simply by publishing fewer outputs.

**Rejected alternative:** Mixing only published predictions into the original all-visible-frame denominator changes the metric meaning.

**Consequence:** Runtime metrics remain available without labels. Accuracy results identify the precise population; unscorable observations cannot disappear from the report.

### 11. Interpolate ground-truth position and size with policy version 1

**Choice:** Reverse the saved timestamp mapping to locate each predicted observation on the original label timeline. At an exact label time use that label. Otherwise select only the two directly adjacent source frames around reference t. With a=(t-t0)/(t1-t0), interpolate each continuous edge p as p(t)=(1-a)*p0+a*p1.

This changes width and height as well as position:

```text
width(t)  = right(t) - left(t) = (1-a)*width0  + a*width1
height(t) = bottom(t) - top(t) = (1-a)*height0 + a*height1
```

Example:

| Time | Continuous edges: left, top, right, bottom | Width | Height |
|---|---|---:|---:|
| 1.000 s | [100,50,140,90] | 40 | 40 |
| 1.020 s | [110,55,160,115] | 50 | 60 |
| 1.040 s | [120,60,180,140] | 60 | 80 |

Both present endpoints must describe the same target and dimensions with no known cut. Both absent endpoints imply absence throughout that interval. Mixed presence/absence is visibility_transition_unresolved. Missing/invalid labels, an identity change, a known cut, or a reference outside the label range is unscorable. Do not cross missing annotation rows, extrapolate, hold the nearest box, or shrink a disappearing box to zero.

Retain the bounding source-frame IDs and times, interval duration, interpolation weight, exact/interpolated/absent/unresolved classification, and policy version for every row. The policy assumes linear motion and edge-size changes between adjacent frames; it does not claim true motion between exposures. Large source intervals remain visible in evidence. A stricter gap policy would require another explicit scoring version.

Only ground truth is interpolated. Later labels can be read during evaluation but are never supplied to the runner. No skipped output, validity flag, or predicted box is synthesized. Metrics requiring unsupported intervals report unavailable values or explicitly limited denominators with their coverage; they never silently present a complete-coverage claim.

**Why:** Adjacent labels can score a pose-time prediction without incorrectly comparing it with its older source frame, while box growth and aspect changes remain represented.

**Rejected alternative:** Position-only interpolation freezes size. Nearest-frame matching, constant aspect ratio, and extrapolation introduce different assumptions without identifying them.

**Consequence:** Version-one predictions can be scored between labels, but visibility boundaries and unsupported reference times remain explicit uncertainty.

### 12. Build and validate independently of the regression workflow

**Choice:** Add src/offline and tools/offline build/install integration outside DRONE_TRACKER_BUILD_TESTS. Use existing FFmpeg, ROS 2 bag, OpenSSL checksum, and platform dependencies. Keep evaluator imports and Offline libraries independent of tests/tracking_regression. Tests can reference the existing formulas and observed behavior without altering suite files.

Add portable arithmetic/geometry/evidence tests, native real-ROS transport integration, and supported ARM64 SDK checks. Use controlled model dependencies for exact behavior tests and a selected RK3576 board for real-model acceptance. Cross-process ROS delivery must be checked in a native ROS environment where supported; QEMU checks cannot stand in for physical board timing.

Board evidence records source/build identities, board/OS/kernel/toolchain, memory/storage/topology, effective models and inputs, commands, exit statuses, permissions, and the system librknnrt.so path/version/checksum against the pinned SDK baseline. Keep recordings/models external. Record unrun checks explicitly.

**Why:** This feature is a normal installed capability, and its evaluator must not acquire a board-only dependency.

**Rejected alternative:** Building Offline only as a regression test target or claiming emulated execution establishes NPU timing would make the capability unavailable or overstate validation.

**Consequence:** Acceptance verifies cache preparation, ROS replay, exact output accounting, current diagnostics, safe EOF/cancellation, and both scoring modes. It does not compare model performance or require success on every scene to prove execution correctness.

## Risks / Trade-offs

- Full decoded clips can exhaust memory. Fail before playback, retain actual cache bytes, and never substitute streaming or shorten inputs.
- ROS delivery and scheduler delays vary across runs. Preserve actual timing and outcomes; do not promise byte-identical event ordering or exact replay of original network latency.
- Output capture can perturb timing or overflow under image load. Use bounded admission with no publication-time disk waits, report its policy, and make every loss visible.
- A closed bag can contain a payload whose ROS publication failed. Preserve publication linkage and outcome so the evaluator never counts the payload alone as a successful output.
- Source headers, bag indices, and video presentation times can refer to different clocks. Require verified alignment and retain every mapping authority.
- Linear labels can be inaccurate during fast motion or visibility changes. Keep interpolation version and interval evidence, and withhold unsupported scores.
- Default diagnostics do not guarantee complete recordings. Independently verify synchronization, sequence continuity, normal endings, and the output inventory.
- Shared ROS orchestration hooks could affect Online. Keep hooks optional, retain current defaults and public protocols, and run existing behavior checks without editing the regression suite.

## Migration Plan

1. Implement shared parameter extensions with Online as the omission default. Keep current launch commands valid and document mode selection with the same parameter file.
2. Add runner modules, mandatory evidence capture, and the version-one run contract. Add evaluator and schema validation independently.
3. Complete focused portable and SDK validation before a retained, identified board run. Add the Offline operations/evaluation guide and update existing parameter and architecture references.
4. Review implementation against both new specifications and the existing Online contracts. Do not synchronize or archive until implementation evidence has been verified.
5. For rollback, select Online or use the previous executable with its previous parameter file. Retain Offline evidence; do not rewrite it for an older evaluator. No running production service or system RKNN Runtime is changed by this planning action.
