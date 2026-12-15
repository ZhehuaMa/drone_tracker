# Verification step 2 — 2026-12-15

This fresh verification reviews `add-rk3576-offline-mode` at base revision
`a5c3e4581b9add7537ee49be0ff4ae39ddbcc698` plus the uncommitted implementation
and Step 1 repairs. Inputs are the [Proposal](./proposal.md), [Design](./design.md),
[Tasks](./tasks.md), [Runner requirements](./specs/rk3576-offline-runner/spec.md),
[Evaluation requirements](./specs/rk3576-offline-evaluation/spec.md),
[implementation evidence](./implementation-validation.md), and [Step 1](./verification-step-1.md).

## Initial scorecard

| Dimension | Result |
|---|---|
| Completeness | 54/54 tasks checked; implementation maps to all 20 runner and 23 evaluation requirements |
| Correctness | All requirement/scenario areas reviewed; five remaining behavior divergences below |
| Coherence | Production factory, owned cache/diagnostics, typed ROS input, unsampled output capture, and independent evaluator follow the design; one existing readability suggestion remains |

Initial counts: **0 CRITICAL, 5 WARNING, 1 SUGGESTION**. No applicable artifact or
verification dimension was skipped. Existing hardware evidence is development-board
validation; this report does not claim new production-board, camera, HDMI, flight,
or Jetson acceptance.

## Requirement and scenario mapping

| Requirement/scenario group | Implementation and evidence |
|---|---|
| Shared modes/model fields and independent existing tools | `src/drone_tracker_main.cpp`, `src/offline/config.cpp`, `src/drone_tracker_node.*`; strict/dormant configuration checks, shared model manifests, unchanged regression files |
| Entire preparation, failure, alignment, rebasing and typed timestamp rules | `src/offline/video_cache.cpp`, `src/offline/clock.h`, `src/offline/message_source.cpp`; lossless/EOF/PTS/allocation/mutation/message tests and retained pre-supply model failure; W4/W5 below refine cancellation and rebasing |
| Real ROS auxiliary delivery, readiness, controls and independent scheduling | `src/offline/ros_adapters.cpp`, `src/offline/playback.cpp`, `src/offline/runner.cpp`; native production-callback/controls/conflict tests and blocked-consumer tests; W3 addresses named remaps |
| Observable source selection and retained-frame lifetime | `src/offline/frame_source.*`, raw FrameSelect/FrameSkip events; queue rejection/skipping/inactive/residual and retained-read-view tests |
| Default current diagnostics, independent endpoints, complete output retention/failure | `src/offline/diagnostics.cpp`, `src/offline/observer.h`, `src/offline/output_recorder.cpp`, production publication hooks; current-run raw diagnostics, per-topic readback and worker/storage fault checks |
| Self-contained run and finalization | `src/offline/runner.cpp`, schemas and ownership guide; retained EOF, model failure, cancellation, forced kill, diagnostic-finalization failure and in-flight EOF evidence |
| Exactly one immutable independent evaluation | `tools/offline/evaluate.py`, `records.py`, `report.py`; CLI rejection, relocated/read-only input and deterministic new-report tests |
| Evidence validation, exact joins, distinct times, source/supply latency | `tools/offline/integrity.py`, `events.py`, `metrics.py`; raw CRC/sequence/pair/identity/hash/call-outcome checks, 80/70/60 ms example and both intact native runs |
| Continuity/control separation, execution/requests/recovery, input/preparation, windows/statistics | `tools/offline/metrics.py`; empty/missing populations, failed calls, request replacement, catch-up counts, nearest-rank and frame conservation tests; W1/W2 refine interval selection |
| Verified optional labels, continuous geometry, complete capture rows/denominators and acquisition | `labels.py`, `scoring.py`; one-pixel/floating geometry, 100/80/60 populations, explicit skip/suppression/misplacement/missing outcomes, round/window acquisition tests |
| Prediction reference time, size-aware interpolation/support/evidence/coverage and no synthetic outputs | `interpolation.py`, `scoring.py`; exact/adjacent/visibility/cut/range cases, delayed publication, real predicted observations and aggregate center-error checks |
| Reports preserve uncertainty and original evidence | Metric descriptors, new-directory reports and read-only/hash tests; incomplete lifecycle evidence remains explicitly unavailable |

The Step 1 counterexamples are now covered: publication outcomes are reconciled in
both directions, capture miss categories remain distinct, acquisition intervals stop
at round boundaries, and prediction center-error distributions retain their population.

## Initial warnings

1. **Catch-up calls use completion time to select a window.**
   `tools/offline/metrics.py:181` filters CatchupEnd/CatchupStep through the events
   whose end timestamp is inside the window. A catch-up call starting at 90 ms,
   lasting 20 ms, and ending at 110 ms is omitted from [0,100 ms). The specification
   requires calls that start inside a window to retain their full duration. Select
   these duration-bearing events by `mono_ns - duration_ns`, preserve complete
   durations, and identify calls finishing after the window.
2. **Unrecovered operational intervals extend after their round ends.**
   `tools/offline/metrics.py:176` uses the window end for every unrecovered clear.
   A clear at 0.5 s in a round ending at 1 s produces a 3.5 s lower bound in a
   four-second clip. Limit observation to the matching RoundEnd and retain the
   ending/truncation reason, without attributing inactive or later-round time to
   this recovery.
3. **Node-specific ROS remappings are not inherited by replay publishers.**
   `src/offline/ros_adapters.cpp:18` creates a separate `offline_inputs` node and
   resolves input/control/output names there. A valid
   `drone_tracker_node:/fpv/gimbal:=/recorded/gimbal` rule applies to production
   subscriptions but not this node. Required readiness times out; optional input
   can be published to the wrong topic. Resolve replay/control/conflict names
   through the production node once and avoid remapping those resolved names again.
4. **Preparation cancellation is disconnected from ROS shutdown.**
   `src/offline/runner.cpp` creates a cancellation flag that is never set, although
   FFmpeg tests it. Message preparation likewise checks only its deadline. SIGINT
   can continue full-cache/message work until its deadline, and the watchdog then
   reports exit 1 instead of interruption 130. Connect an owned cancellation flag
   to ROS shutdown, check it in message preparation, and retain interruption on a
   budget expiry during cancellation.
5. **Rebasing can introduce an unchecked microsecond collision.**
   `src/offline/video_cache.cpp:128` validates source-relative microsecond bins, but
   `src/offline/playback.cpp:43` truncates after adding the epoch offset. Distinct
   relative timestamps 999 ns and 1001 ns pass source validation but both truncate
   to 1 microsecond after adding an epoch offset of 1 ns. Validate the entire
   rebased frame schedule before timed release, using the same conversion as playback.

The first two counterexamples were run against deterministic fixtures and returned
the incorrect values above (script exit 0). The remaining three are direct source
traces with focused regression cases required during Apply. Existing host tests
pass **19/19** before these fixes.

## Suggestion

The existing Step 1 readability suggestion remains: some new modules use compressed
multi-action lines. A later focused readability pass can split the largest routines.
This is nonblocking and does not authorize an unrelated rewrite.

## Fix outcome

All five warnings were repaired through `openspec-apply-change` for this exact
change. Tasks 2.4, 3.3, 5.4, 7.2, and 7.4 were reopened, checked against their
current task locations, and restored individually only after the relevant checks
passed. Refreshed Apply reports **54/54, `all_done`**. It returned no lifecycle
actions or operation guidance.

- W1: `tools/offline/metrics.py:201` joins successful `InitializeEnd` to the exact
  `CatchupEnd` by run/round/update identity. Production does not populate
  `CatchupEnd.duration_ns`, so reading that field had also produced false zero
  durations. The repaired formula matches the established regression calculation
  without importing or changing regression code. Zero-step initialization is not
  counted as catch-up. Phase and step start times select windows; complete
  durations and after-window flags remain available.
  `tools/offline/integrity.py:139` also checks initialization/summary pairing, step
  counts/outcomes, and timing conservation before authoritative metrics.
- W2: `tools/offline/metrics.py:180` bounds unrecovered observations by the exact
  matching `RoundEnd` or window end, and retains the ending reason and truncation.
- W3: `src/offline/ros_adapters.cpp:16` resolves input, control, and output-conflict
  names through the production node. Its separate publisher node shares that ROS
  context but disables another global remap pass. Production callbacks and QoS
  remain unchanged. Tests cover node-specific gimbal, trigger, and bbox remaps
  plus a second rule that would expose incorrect remap chaining.
- W4: `src/offline/runner.cpp:146` registers a shutdown callback with a weakly
  owned atomic cancellation flag. Video and message preparation observe it;
  callback lifetime cannot retain a destroyed run. A watchdog expiry after
  interruption retains cancellation status 130 and incomplete evidence.
  `src/offline/message_source.cpp:30` checks cancellation before opening each bag
  and while reading it.
- W5: `src/offline/clock.h:54` checks rebased frame timestamps using the actual
  production microsecond conversion. `src/offline/runner.cpp:242` validates the
  entire schedule before initial release; `src/offline/playback.cpp` uses the same
  arithmetic. The focused test demonstrates a source-valid pair that collides
  only after the epoch offset is added.

Additional changes are the focused C++ checks in `src/offline/tests/core_test.cpp`
and `src/offline/tests/input_transport_test.cpp`, evaluator cases in
`tools/offline/tests/test_evaluator.py`, API declarations in the corresponding
headers, and the operations/evaluation/component ownership guides. Tracking
algorithm semantics, diagnostic event formats, and regression files/interfaces
are unchanged.

## Commands, identities, and results

All new retained evidence is under
`/home/mzh/nickluo/offline-validation-20261215/`.

| Check | Result |
|---|---|
| `/home/mzh/miniconda3/bin/python -B -m unittest discover -s tools/offline/tests -v` | 21/21 passed, exit 0 |
| Supported build backend helper with `--test --artifacts-dir /home/mzh/nickluo/offline-build-20261215 --jobs 6` and `DRONE_TEST_REGEX=offline_` | ARM64 build and 4/4 Offline CTests passed, exit 0; `verify-step-2-sdk-tests.log` |
| Reevaluate unchanged `run-final-smoke` and `run-prediction-slow` using the source evaluator | Both exit 0, zero integrity issues; outputs `verify-step-2-evaluation-final-smoke` and `verify-step-2-evaluation-prediction-slow` |
| Native candidate `offline_input_transport_tests` | Exit 0, real production callbacks and named remaps |
| Native SIGINT during cache preparation | Exit 130 after 0.216 s; observed `state=preparing` and 209,793,024 resident bytes; explicit incomplete cancellation and zero timed frames |
| Native real-model execution with production-node-specific gimbal/trigger/bbox remaps | Runner exit 0, complete EOF; off-board closed-run evaluator exit 0, zero issues across 18,008 diagnostic events and 2,119 outputs |
| `openspec validate add-rk3576-offline-mode --strict`; `git diff --check` | Both exit 0; Apply 54/54 `all_done` |
| Regression-source diff | Empty; files and interfaces unchanged |

The exact build invocation uses the repository's existing backend functions,
with source/Git mounts read-only and the container network disabled:

```bash
bash -c 'set -euo pipefail
source scripts/lib/build_backend.sh
drone_build_defaults "$PWD"
drone_parse_build_options --test --artifacts-dir /home/mzh/nickluo/offline-build-20261215 --jobs 6
DRONE_TEST_REGEX="offline_"
drone_check_build_image
drone_run_repository_build'
```

The amd64 compiler image is
`sha256:025d0aa88983b0646a1b7a4d25cbc13dc96a6206e0148475bbfd5fad15057421`;
its deployment output is ARM aarch64. The new executable SHA-256 is
`9050956935aa0b345180ae95acbd6e65578d1b74a0561de6a0835641363ef81c`.
Retained candidate binaries/configurations and native results are in
`verify-step-2-candidate/`. The board counterpart is
`/home/firefly/offline-validation-20261215/verify-step-2-candidate/`; the previous
board installation was not overwritten. `verify-step-2-native.py`,
`verify-step-2-native.log`, and `verify-step-2-candidate/native-results.json`
retain exact commands, process statuses, signal observation, and completion.
The authoritative mapped evaluation is `verify-step-2-evaluation-mapped-closed`,
created only after the native process ended and its closed evidence was copied.

Source identity is retained as `verify-step-2-source-files-sha256.json`,
`verify-step-2-tracked-changes.patch`, and `verify-step-2-source-snapshot.tar.gz`.
The snapshot SHA-256 is
`82b2284364a9df6b6ddc03315536600e6dd6c0f8d27be1ccae3d4f5bddfa28a0`.
The base revision remains the one stated above because committing is a later job.

Native tests reused the identified 1613 source, recorded gimbal bag, shared model
files, and labels from the [implementation evidence](./implementation-validation.md).
The new run manifest rechecks their actual hashes. Its source video checksum is
`9d4f4571449ba69176aef1d7798b2f6e9780b7afbff2707f69ea64f99d7d0382`.
Reevaluation now measures actual catch-up phase durations of 216.215 ms and
639.139 ms for the two unchanged retained runs, instead of their prior false zeroes.

Board preflight again identified Firefly ROC-RK3576-PC-EXT, Ubuntu 22.04.5,
kernel `6.1.141-rt52`, about 7.7 GiB RAM with 7.1 GiB available, no swap, and
18 GiB available storage. Tracker and shared diagnostics services were inactive;
device permissions were rechecked. System Runtime resolves to
`/usr/lib/librknnrt.so`, version 2.3.2, SHA-256
`d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`,
matching the pinned SDK baseline. No system Runtime or production release changed.
The first version-inspection command used unavailable board `rg` (exit 127);
retrying with installed `grep` returned the embedded version successfully (exit 0).

`clang-tidy` and `clangd` were unavailable, so those lint/language-server checks
were not run. The supported compiler/tests passed. Existing unrelated checks were
not repeated; no camera, display, production-board, flight, or Jetson hardware
acceptance is claimed. No blocker, commit, or archive occurred.

The initial verification counts remain **0 CRITICAL, 5 WARNING, 1 SUGGESTION**.
All five warnings have tested repairs. A fresh independent step must verify them;
this step does not infer zero findings from its own changes.
