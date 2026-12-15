# Verification step 3 — 2026-12-15

This fresh independent review verifies `add-rk3576-offline-mode` after the repairs
in [Step 1](./verification-step-1.md) and [Step 2](./verification-step-2.md). It reads
the [Proposal](./proposal.md), [Design](./design.md), [Tasks](./tasks.md),
[Runner specification](./specs/rk3576-offline-runner/spec.md),
[Evaluation specification](./specs/rk3576-offline-evaluation/spec.md), and
[implementation validation](./implementation-validation.md).

The source base is `a5c3e4581b9add7537ee49be0ff4ae39ddbcc698` on `rk3576`, with the
uncommitted implementation and prior repairs. No implementation file changed in
this step. All 56 files in the retained Step 2 source manifest still match their
SHA-256 checksums. The retained candidate executable independently checks as
`9050956935aa0b345180ae95acbd6e65578d1b74a0561de6a0835641363ef81c`.

## Scorecard

| Dimension | Result |
|---|---|
| Completeness | 54/54 tracked tasks complete; all 20 runner and 23 evaluator requirements have implementation and evidence |
| Correctness | All 43 added requirements and their 49 scenarios reviewed; no remaining actionable divergence found |
| Coherence | Production pipeline, input/output ownership, independent evaluation, and platform dependency boundaries follow the design; one existing readability suggestion remains |

**Findings: 0 CRITICAL, 0 WARNING, 1 SUGGESTION.** No planning artifact or applicable
verification dimension was skipped. Verification uses source inspection, focused
tests, newly generated evaluations, and identified retained SDK/native evidence.
It does not claim a new hardware run or acceptance beyond the recorded scope.

## Completeness and requirement mapping

OpenSpec resolves the repository-local `spec-driven` change and all four artifact
types. Apply reports 54/54 tasks and `all_done`; that status was treated as task
evidence rather than a verification verdict. Both readable delta specifications
contain only added requirements. There are no removal or rename entries to check.

| Runner requirement group | Implementation and scenario evidence reviewed |
|---|---|
| Normal parameter format; shared model replacement; existing tools remain independent | `src/drone_tracker_main.cpp:34`, `src/offline/config.cpp`, `src/drone_tracker_node.cpp`, CMake and parameter/launch changes. Mode selection precedes device construction, omitted mode retains Online, dormant paths are not opened, model contents come from the production factory, and regression sources/interfaces are unchanged. Configuration tests cover switch/default/error cases. |
| Complete video preparation; preparation failure prevents playback | `src/offline/video_cache.cpp`, `src/offline/tests/core_test.cpp`, `src/offline/tests/generate_fixture.py`. Decoder ownership ends before timed release. Luminance, dimensions, presentation times and ending boundary are retained; unsupported input, changing dimensions, repeated/missing times, mutation, and tail allocation failure are rejected. The native full-cache and pre-supply failure evidence is retained. |
| Explicit input alignment; one rebasing offset; declared typed timestamp rewriting | `src/offline/clock.h`, `src/offline/message_source.cpp`, `src/offline/ros_adapters.cpp:8`. Explicit source origin, rational video timing, separate bag indexing times and checked integer arithmetic remain distinct. Typed IMU/Odometry/Header adapters change only declared timestamp fields. Split bags and malformed timestamps have focused checks. |
| ROS auxiliary delivery; topic selection/readiness; recorded control authority | `src/offline/ros_adapters.cpp:16`, `src/offline/runner.cpp:230`, production callback observers, `src/offline/tests/input_transport_test.cpp`. Production-resolved names, compatible policies, initial actual gimbal acknowledgment and conflict rejection are exercised through ROS. Recorded ON/OFF controls change rounds without rewinding the source. |
| Independent original schedule; observable selection; retained cached-frame lifetime | `src/offline/playback.cpp`, `src/offline/frame_source.cpp`, retained Gray8 frames and production FrameSelect/FrameSkip diagnostics. Tests cover a 388 ms blocked consumer, queue rejection, inactive admission, retained frame/read-view ownership, and parked/repeated cancellation. Raw event reconciliation distinguishes accepted-but-skipped inputs from rejected and residual inputs. |
| Default current diagnostics; independent topic publication completion | `src/offline/diagnostics.cpp`, `src/offline/observer.h`, `src/drone_tracker_node.cpp:1782`. Owned worker PID/version/drop checks precede release. Exact bbox/LOS payloads, source/reference identities and independent call outcomes/endpoints remain available. Current raw diagnostic segments are checked independently of historical exports. |
| Complete output retention; visible capture failure | `src/offline/output_recorder.cpp`, observer hooks for bbox/LOS/state/status/enabled images, and recorder tests. Bounded admission includes in-flight payloads, recording is unsampled, and closed-bag readback is reconciled with offers and writes. Failed-call payloads remain distinct; overflow and open/write/flush/close failures remain incomplete. |
| Self-contained run; failure and resource ownership | `src/offline/runner.cpp`, `src/offline/schema/`, `src/offline/README.md`. Configuration snapshots, identities, clocks, frame/replay/publication maps, checksums and actual statuses are retained. Supplier, production accesses, callbacks, writer and owned diagnostic worker finish in the documented order. Native EOF, model failure, interruption, forced kill and diagnostic-finalization failure evidence does not introduce a dummy frame or fabricated completion. |

| Evaluator requirement group | Implementation and scenario evidence reviewed |
|---|---|
| Exactly one saved run; execution-independent evaluation | `tools/offline/evaluate.py`, `records.py`, installed wrapper and CMake rules. The interface rejects extra run/model/baseline arguments, uses a new destination, and reads without ROS/NPU/model execution. Relocated/read-only/deterministic report tests cover independence and destination protection. |
| Evidence validation; exact output identities | `tools/offline/integrity.py`, `events.py`. Closed file inventory/hashes, raw CRC/sequence/commit/end records, lifecycle/event pairs, request terminal outcomes, publication payload/outcome joins in both directions, source admission and closed-bag counts are reconciled before authoritative metrics. Altered, duplicate, missing and partial evidence tests remain passing. |
| Distinct times; source and supply latency | `tools/offline/metrics.py`. Scheduled source time, actual supply, observation reference and independent successful bbox/LOS completion times remain separate. The deterministic 80/70/60 ms example and failed-topic test pass; bag writes and subscriber receipt do not substitute for publication completion. |
| Continuity; observation/control separation | `tools/offline/metrics.py:81`. Bbox validity/counts, invalid spans, publication gaps, initial no-output duration, LOS validity and suppression use their named populations. OFF notifications are excluded from frame publications and scores. Empty complete windows retain their known gap and empty-denominator status. |
| Processing/requests; recovery; preparation/input metrics; statistics/windows | `tools/offline/metrics.py:127`, `integrity.py:139`. Exact joins retain update/detector durations, inference/request outcomes, queue waits, source-to-consumption ages, actual clear reasons, initialization and catch-up. Recovery bounds stop at the matching round end. Calls belong to windows by their start and retain full duration; nearest-rank statistics and zero/no-event/incomplete states stay distinct. Full source inventory, cache bytes/memory and supply/disposition metrics remain inspectable. |
| Verified optional labels; continuous box geometry | `tools/offline/labels.py`, `scoring.py`, `interpolation.py`. Source checksum, row order/time, target, dimensions and geometry bind the labels to the saved source map. Inclusive right/bottom edges gain one; floating output geometry remains unrounded. Operational evaluation remains available without labels. |
| Complete capture-time scoring; explicit denominators; acquisition/miss intervals | `tools/offline/scoring.py`. Every active source frame retains its status, including known skips, suppression, invalid/misplaced outputs and missing evidence. The 100/80/60 population checks, IoU cutoffs, one-pixel geometry, no-absent denominator, round/OFF boundaries and clipped acquisition/reacquisition tests pass. Known losses remain misses; missing capture evidence makes affected accuracy unavailable. |
| Prediction reference time; interpolation of position and size; support limits | `tools/offline/interpolation.py`, `scoring.py`. Only adjacent valid labels support interpolation of all four continuous edges. Exact/absent/mixed visibility, cuts, missing rows, identity/dimension changes and range boundaries have explicit outcomes. The 1.020 s example yields the expected 50 by 60 box; publication delay does not choose its label. |
| Prediction evidence/coverage; no manufactured results | `tools/offline/scoring.py`, detailed observation CSV and metric populations. Actual predicted observations retain their identity, reference, bounding labels, weight, geometry and policy. Exact/interpolated/unresolved counts and center-error populations remain explicit. Predictions do not fill missing capture-time outputs. Fresh evaluation of the real prediction run preserves 164 observations, 163 scorable and one unresolved. |
| Reports preserve uncertainty and original evidence | `tools/offline/report.py`, evaluator integration tests. Versioned metrics, settings/source identities, frame/observation CSVs and the English report are deterministic in a new directory. Empty denominators, missing labels and incomplete evidence remain distinct, and the source run is unchanged. |

## Independent checks of prior repairs

All nine warning repairs from Steps 1 and 2 are present and covered:

1. Full source-time acquisition/miss segments end at inactive/new-round boundaries
   before window clipping, preserving original onset and truncation.
2. Captured publication success, validity, identities, call durations and timing
   bounds reconcile with exact raw observation/start/end events in both directions.
3. Suppressed, skipped, misplaced, invalid, failed and missing capture outcomes
   remain distinct.
4. Predicted center error has an aggregate pixel distribution and explicit valid,
   visible, scorable observation population in machine and English reports.
5. Catch-up duration uses exact `InitializeEnd` to `CatchupEnd` joins, with step
   conservation and start-based window selection rather than a false zero field.
6. Unrecovered operational intervals end at `RoundEnd` or the window boundary.
7. Replay publishers use names resolved by the production node once, including
   node-specific remaps, without a second remap pass.
8. ROS shutdown sets an owned cancellation flag checked by cache/message
   preparation; interruption retains exit 130 even on a later budget expiry.
9. The complete rebased frame schedule is checked for microsecond conversion
   collisions before timed release, using the same conversion as playback.

The current implementation hashes match the tested Step 2 candidate. Its retained
native mapped-input test and cache-preparation SIGINT evidence therefore remain
applicable. The SIGINT observation was `preparing`, with 209,793,024 resident bytes;
it returned 130 after 0.216 seconds and supplied zero timed frames. This step did
not repeat that hardware execution.

## Commands and evidence

| Check performed in this step | Result |
|---|---|
| `/home/mzh/miniconda3/bin/python -B -m unittest discover -s tools/offline/tests -v` | 21/21 passed, exit 0 |
| `openspec validate add-rk3576-offline-mode --strict` | Exit 0 |
| `git diff --check` | Exit 0 |
| `git diff -- tests/tracking_regression` | Exit 0, empty |
| Compare all entries in retained `verify-step-2-source-files-sha256.json` to the current checkout | 56 files, zero mismatches, script exit 0 |
| SHA-256 of retained Step 2 candidate `drone_tracker_node` | Matches `9050956935aa0b345180ae95acbd6e65578d1b74a0561de6a0835641363ef81c`, exit 0 |
| Source evaluator on untouched Step 2 `run-mapped`, with retained `analysis-basic.json`, new `verify-step-3-evaluation-mapped` | Exit 0; 18,008 diagnostic events, 2,119 outputs, zero integrity issues |
| Source evaluator on untouched `run-prediction-slow`, same settings, new `verify-step-3-evaluation-prediction-slow` | Exit 0; 8,679 events, 1,023 outputs, zero integrity issues; 164 predictions, 163 scorable, one unresolved |

The two new evaluations and machine-readable check record are retained beneath
`/home/mzh/nickluo/offline-validation-20261215/`. Evaluation uses the base conda
interpreter on the x86_64 host. It loads neither ROS nor NPU libraries/models.
The prediction center-error result has 163 samples and mean
3.997358427883835 pixels; capture-time accuracy for that predicted population
remains unavailable as required.

Native input/model identities remain those in the linked implementation and Step 2
reports. They identify the 1613 source recording, recorded gimbal data, verified
human labels, YOLO zoo detector, and FP16 NanoTrack model contents. The retained
development board is Firefly ROC-RK3576-PC-EXT with Ubuntu 22.04.5,
`6.1.141-rt52`, RKNPU driver 0.9.8, and system `/usr/lib/librknnrt.so` version
2.3.2. Its independently checked SHA-256
`d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`
matches the pinned SDK baseline. This step does not recheck or change the board.

No C++ source changed, so the supported SDK build was not repeated. The matching
Step 2 SDK result is 4/4 passed. Original board installation/evaluator copies
predate the repairs; the later six-clip job must rebuild/install the committed
source and use that identity. `clang-tidy` and `clangd` were unavailable in prior
build validation. No new production-board, physical camera/HDMI, flight, or Jetson
hardware acceptance is claimed. These limits do not conceal an unverified
planning artifact or change the feature's acceptance scope.

## Findings and final assessment

- **CRITICAL: 0.**
- **WARNING: 0.**
- **SUGGESTION: 1.** Some new implementation routines use compressed multi-action
  lines, such as `src/offline/runner.cpp` and `tools/offline/metrics.py`. A later
  focused readability pass could split the largest routines into named helpers.
  This is the existing nonblocking maintainability suggestion, not a request to
  broaden the current change.

No critical issues or warnings remain in this independent verification. One
readability suggestion remains. No Apply repairs were needed, and no commit or
archive was performed.
