# Verify-fix summary

## 2026-12-17

Change `replace-rotation-kalman-filter`. Status is incomplete. Source revision `b9e152589a8907140146e4fe4fd530e3407f6e27` on `codex/replace-rotation-kalman-filter`.

The apply preflight found 0 of 18 [tasks](./tasks.md) complete. `openspec list --json`, `openspec status --change replace-rotation-kalman-filter --json`, and `openspec instructions apply --change replace-rotation-kalman-filter --json` each exited 0.

`openspec validate replace-rotation-kalman-filter --type change --strict --json` exited 0. The change passed structural validation with no schema issues.

This run stopped before implementation and operational verification because the apply agent identified `drone_interceptor`, an external package, as a consumer of the published target boxes for strike guidance. No fixes were applied. This summary is the only file changed during the run. The RK3576 build, replay, and production-board checks were skipped.

Zero implementation verify-fix steps ran. CRITICAL, WARNING, and SUGGESTION counts are not verified.

## 2026-12-17, 12:01 CST

Change `replace-rotation-kalman-filter`. Status is incomplete. The local OpenSpec preflight ran on macOS arm64 at source revision `b9e152589a8907140146e4fe4fd530e3407f6e27` on branch `codex/replace-rotation-kalman-filter`.

The apply agent confirmed the `spec-driven` schema and 0 of 18 [tasks](./tasks.md) complete. The commands `openspec list --json`, `openspec status --change replace-rotation-kalman-filter --json`, and `openspec instructions apply --change replace-rotation-kalman-filter --json` each exited 0. The CLI reported `ready`.

The verification agent ran `openspec validate replace-rotation-kalman-filter --type change --strict --json`. It exited 0 with zero schema issues.

This run stopped after preflight because the agents identified a production consumer that used the published target boxes for strike guidance. Zero functional verify-fix steps ran. The CRITICAL, WARNING, and SUGGESTION counts are not verified.

This summary was the only file updated. No fixes were applied. The RK3576 build, recording replay, and production-board tests were skipped.

## 2026-12-17, 12:20 CST

Change `replace-rotation-kalman-filter`. Status is incomplete. Local preflight ran on macOS arm64 at source revision `69cf9ed2cd26749dba5abad4ed485fd24685f930` on branch `codex/replace-rotation-kalman-filter`.

`openspec list --json`, `openspec status --change replace-rotation-kalman-filter --json`, and `openspec instructions apply --change replace-rotation-kalman-filter --json` exited 0. OpenSpec reported the `spec-driven` schema and the `ready` apply state, with 0 of 18 [tasks](./tasks.md) complete.

The apply agent stopped after identifying strike guidance as a downstream use of the published target observations. The agent did a read-only SSH environment check before this connection was confirmed. It made no board changes.

The verification agent ran `openspec validate replace-rotation-kalman-filter --type change --strict --json`. It exited 0 with one valid change and zero schema issues.

The production strike-guidance use blocked functional verification. One verification preflight ran and zero functional verify-fix steps ran. CRITICAL, WARNING, and SUGGESTION counts are not verified.

This summary is the only file updated. No fixes were applied. The RK3576 build, recording replay, and functional board tests were skipped.

## 2026-12-17, 12:25 CST

The `replace-rotation-kalman-filter` verify-fix run ended incomplete at source revision `69cf9ed2cd26`. Apply stopped at 0 of 18 tasks. The agents identified terminal guidance as a downstream use of the target-box feed affected by the requested changes. This run covered OpenSpec document structure only.

The structural preflight ran `openspec list --json`, `openspec status --change replace-rotation-kalman-filter --json`, and `openspec validate replace-rotation-kalman-filter --type change --strict --json`. Each command exited 0. Strict validation reported one valid change and zero document-structure issues.

The physical guidance use blocked functional verification and repair. Zero functional verify-fix steps ran. CRITICAL, WARNING, and SUGGESTION counts are not verified. Any remaining findings are unknown.

This summary was the only file changed. The apply agent made a read-only SSH check of the RK3576 board. No services were stopped, and no builds, replays, or functional board tests ran.

## 2026-12-17, 18:06 CST

Change `replace-rotation-kalman-filter`. Status is in progress at the start of a new verify-fix run. Source revision `69cf9ed2cd26749dba5abad4ed485fd24685f930` on branch `codex/replace-rotation-kalman-filter`.

A fresh apply continuation completed tasks 1.1 through 5.2, leaving task 5.3 unchecked, for 17 of 18 [Tasks](./tasks.md) complete. Its evidence is recorded in [Validation](./validation-20261217.md). The ARM64 build initially exited 8; after fixes, the relevant tracking, ROS, recording, diagnostics, and HDMI tests passed. On `firefly1`, all 12 matched-recording replay runs completed with exit status 0 for both `enable_dcf` settings. The board reported system `librknnrt.so` version 2.3.2 and SHA-256 `d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`, matching the recipe baseline. The ARM64 container lacked production CPU 6/7 topology and the complete FFmpeg feature set for a few container-only checks. The board had no SC233HGS camera attached.

Task 5.3 remains blocked because the HDMI connector on `firefly1` is disconnected. That prevents the required continuous HDMI and recording workload, including at least 20 ON/OFF rounds and 60 seconds of combined load. The application stopped with this blocker rather than marking the task complete.

Current verify-fix step: not verified. The CRITICAL, WARNING, and SUGGESTION counts are unknown until the first fresh verification agent reports.

### 2026-12-17, 18:17 CST verify-fix step 1

The first fresh verification and repair agent completed one verify-fix step. Before fixes, it reported one CRITICAL issue, one WARNING issue, and zero SUGGESTION issues. After the actionable repair, the latest verification report remains at one CRITICAL issue, zero WARNING issues, and zero SUGGESTION issues. OpenSpec remains at 17 of 18 tasks complete.

The agent fixed the WARNING by removing stale rotation-compensated-filter guidance and clarifying DCF threshold ownership in `docs/architecture/ALGORITHM_REVIEW.md:53`, `src/hybrid_tracker/dcf_tracker.h:106`, `parameters/drone_tracker_params.yaml:39`, `parameters/balloon_tracker_params.yaml:36`, `parameters/rk3576_ar0234_camera_params.yaml:177`, and `parameters/rk3576_video_params.yaml:175`. Ruby YAML parsing of those profiles exited 0. A Python PyYAML check exited 1 because PyYAML was unavailable, so Ruby was used as the completed syntax check.

The unresolved CRITICAL finding is that task 5.3 cannot run its required continuous HDMI and recording workload. `firefly1` reports `/sys/class/drm/card0-HDMI-A-1` as disconnected. No SC233HGS production camera is attached. No direct `/dev/rknpu*` character device is exposed even though the RKNPU platform driver is bound. The current cross-build and tests were also not rerun because the required `colima-ros2-arm64` Docker context daemon was unavailable.

The verification agent did run board inspection over `ssh firefly1`, and those commands exited 0. It confirmed Firefly ROC-RK3576-PC-EXT hardware, Ubuntu 22.04.5, kernel `6.1.141-rt52`, GCC 11.4.0, CMake 3.22.1, eight CPU cores, 7.7 GiB RAM, and 13.5 GiB free root storage. The RKNPU runtime independently reports version 2.3.2 with SHA-256 `d31fc19c85b85f6091b2bd0f6af9d962d526a4e410bfb536402ec92bac738e8`, matching the recipe baseline. `drone-tracker.service` and the separate `drone-interceptor.service` were absent, and `rknn_server.service` was inactive.

Outcome: incomplete. The loop stopped after step 1 because the remaining CRITICAL issue depends on unavailable external hardware, an approved camera fixture, observable NPU access, and a running build container. No further verify-fix step can resolve those prerequisites from the repository. The parent-owned summary was the only additional file updated in this step.

## 2026-12-17, 20:40 CST

Change `replace-rotation-kalman-filter`. Status is in progress at the start of a new verify-fix run. Source revision `69cf9ed2cd26749dba5abad4ed485fd24685f930` on branch `codex/replace-rotation-kalman-filter`, plus the change's uncommitted working-tree edits.

A fresh apply agent completed task 5.3, bringing [Tasks](./tasks.md) to 18 of 18 complete. The production-board procedure and acceptance results are recorded in [Board validation](./board-validation-20261217.md). The agent also guarded the RK3576-only `observation_active_` assignment in `src/drone_tracker_node.cpp` so the shared end-of-input path still compiles for Jetson.

The `firefly-production` candidate run completed 20 ON/OFF rounds in 145.71 seconds, with 127.62 seconds of combined ON load. All 20 bags passed readback and session checks with both IMU streams, a final invalid control box, no old LOS topic, and no post-OFF frame boxes. The candidate workload and session checker exited 0. The board was restored to its original production deployment afterward.

The ARM64 build completed, but `./build.sh --backend arm64 --test` exited 8 because four container-only checks require an `ffmpeg` executable that is absent from the build image. The other 75 of 79 tests passed. `openspec validate --strict` exited 0.

Current verify-fix step: not verified. The CRITICAL, WARNING, and SUGGESTION counts are unknown until the first fresh verification agent reports.

### 2026-12-17, 21:12 CST verify-fix step 1

The first fresh verification and repair agent reported 4 CRITICAL, 2 WARNING, and 0 SUGGESTION issues before fixes. It repaired all six findings:

- Schema-2 standalone fixtures now permit omitted pose data, while schema-1 legacy fixtures retain their initial-pose requirement. Preparation, validation, playback, and comparison identity implement the distinction.
- Offline-only required-gimbal readiness again has a production callback. It acknowledges raw samples without retaining orientation history or affecting prediction; online tracking still has no tracking-only gimbal endpoint.
- Historical paired diagnostics decode legacy LOS event IDs and retain protocol-aware integrity checks and metrics. Standalone runs mark LOS-only metrics `not_applicable`; current code does not emit LOS events.
- Both sequential replay templates use `camera: {}`, and replay configuration writing closes the empty map correctly.
- The replay duplicate-frame test now checks independent output with `consumed=true` rather than the retired `consumed=false` behavior.
- Stale rotation-compensation and explicit-intrinsics guidance was corrected in documentation and comments.

Files changed by the repairs were `src/drone_tracker_node.cpp`, `src/drone_tracker_node.h`, `src/offline/tests/input_transport_test.cpp`, `src/diagnostics/event.h`, `src/diagnostics/inspect.cpp`, `tools/offline/integrity.py`, `tools/offline/metrics.py`, `src/replay/replay_config.cpp`, `src/replay/tests/replay_test.cpp`, `parameters/replay_fp16.yaml`, `parameters/replay_int8.yaml`, `tests/tracking_regression/baseline.py`, `tests/tracking_regression/collect.py`, `tests/tracking_regression/configuration.py`, `tests/tracking_regression/identity.py`, `tests/tracking_regression/metrics.py`, `tests/tracking_regression/prepare_fixture.py`, `tests/tracking_regression/realtime_source.cpp`, `tests/tracking_regression/verify_fixture.py`, `tests/tracking_regression/tests/realtime_source_test.cpp`, `tests/tracking_regression/tests/test_fixture.py`, `tests/tracking_regression/tests/test_identity.py`, `tests/tracking_regression/tests/test_observations.py`, `docs/README.md`, `docs/architecture/RK3576_REFACTORING_PLAN.md`, `parameters/README.md`, `src/hybrid_tracker/dcf_tracker.h`, `src/platform/README.md`, and `tests/tracking_regression/README.md`.

Validation included strict OpenSpec validation and `git diff --check`, both exit 0; the full ARM64 build with 75 of 79 tests passing and four known missing-FFmpeg container failures; and focused replay, Offline transport, observation, evaluator, comparison, and no-pose fixture tests. The focused passing counts were 1/1 replay, 7/7 observation, 22/22 evaluator, 15/15 comparison, and 4/4 variable-comparison tests. The final ARM64 Python run had 107 tests with one missing-FFmpeg error and one explicit skip.

The agent's post-repair self-assessment reported 0 CRITICAL, 0 WARNING, and 0 SUGGESTION issues. Under the verify-fix protocol, those are not the latest independent verification counts because a fresh agent must verify after an apply. Step 1 is complete; the run remains in progress pending step 2.

One evidence limitation remains: the repaired node executable has SHA-256 prefix `b3179976`, while the accepted board candidate has prefix `f4578c84`. A fresh production-board run is needed to extend [Board validation](./board-validation-20261217.md) to the current repaired source. No board services were touched during step 1.

### 2026-12-17, 21:42 CST verify-fix step 2

The second fresh verification agent reported 0 CRITICAL, 4 WARNING, and 1 SUGGESTION issues before fixes. It repaired all five findings:

- DCF-enabled display candidates no longer receive an extra smoothing pass. Delayed YOLO comparisons in DCF-off mode now retain the intended NanoTrack candidate rather than raw output. Prediction remains center-filter based.
- Current diagnostic runs advertise the standalone protocol with `RunStart.values[6]=3`. Unmarked historical format-2 runs default to paired validation, so missing LOS evidence remains incomplete instead of being accepted as standalone.
- Bag readback tests now match every stored box to a distinct live publication, including timestamp, frame ID, re-anchor marker, floating-point geometry, and empty results.
- Documentation now agrees with implementation for repeated timestamps, reference-lag formulas, historical paired diagnostics, and removed rotation compensation.
- The SUGGESTION fix removed temporary `MAIN_AFTER` tracing and clarified the single-box sampling error message.

Files changed by the repairs were `src/hybrid_tracker/hybrid_tracker.cpp`, `src/hybrid_tracker/hybrid_tracker.h`, `src/diagnostics/client.cpp`, `src/recording/config.cpp`, `src/hybrid_tracker/tests/diagnostic_test_access.h`, `src/hybrid_tracker/tests/diagnostic_tracker_test.cpp`, `src/tests/ros_video_test.cpp`, `tests/tracking_regression/collect.py`, `tests/tracking_regression/metrics.py`, `tests/tracking_regression/tests/test_observations.py`, `tools/offline/events.py`, `tools/offline/integrity.py`, `tools/offline/metrics.py`, `tools/offline/tests/test_evaluator.py`, `docs/architecture/ALGORITHM_REVIEW.md`, `docs/testing/offline-evaluation.md`, `docs/testing/tracking-regression/diagnostic_contract.md`, `docs/testing/tracking-regression/metrics.md`, `src/diagnostics/README.md`, and `src/platform/README.md`. [Board validation](./board-validation-20261217.md) and six `board-verify2-*` evidence artifacts were also added or updated.

Strict OpenSpec validation and `git diff --check` exited 0. The full ARM64 build again passed 75 of 79 tests, with only the four known missing-FFmpeg container checks failing. Focused DCF diagnostics exited 0; observation tests passed 8/8 and Offline evaluator tests passed 22/22.

The current-source candidate SHA-256 is `2930f5548051879111337107784df8f844e0d03af0e5598ee9062165f547a57a`. Its production workload exited 0 after 20 rounds and 144.777 seconds, including 126.696 seconds of combined ON load. All 40 triggers succeeded on the first attempt. All 20 bags passed readback and session checks with zero errors, both IMU streams, and no queue or middleware loss. Diagnostics recorded 6,641 frame boxes plus 20 OFF controls, standalone marker 3, and zero LOS events. HDMI OFF latency was at most 26.248 ms, and all 20 camera-video rounds had `encoded == written`. Production services and files were restored afterward.

The agent's post-repair self-assessment reported 0 CRITICAL, 0 WARNING, and 0 SUGGESTION issues. These are not the final independent counts because step 2 applied fixes. The run remains in progress pending a fresh step-3 verification. Remaining environmental limits are the four missing-FFmpeg container checks, no trackable object in the live camera scene, unmeasured separate NPU memory, no matching clang-tidy binary, and no Jetson hardware environment. No unresolved blocker was reported.

### 2026-12-17, 21:47 CST verify-fix step 3 and final outcome

The third fresh sub-agent failed before verification started. The local CC Switch proxy returned HTTP 400 for the Codex `/responses` endpoint because the selected upstream model rejected the inherited reasoning configuration. The error stated: `This model always reasons; use reasoning effort low, high or max.` No verification report, issue counts, fixes, or file changes were produced by this sub-agent.

Outcome: incomplete, as required by the verify-fix protocol when a sub-agent cannot run verification. Two verify-fix steps completed; a third step was attempted but blocked before verification. The latest independent pre-repair counts are therefore step 2's 0 CRITICAL, 4 WARNING, and 1 SUGGESTION issues. Step 2 repaired those findings and its self-assessment found none remaining, but final post-repair counts are **not verified** because the required fresh step-3 verification did not run.

No remaining SUGGESTION issues are confirmed. Step 2 repaired its only SUGGESTION, but a fresh verification could not confirm the final count. The unresolved blocker is the sub-agent model-proxy reasoning-configuration error, not a repository or board failure. The change remains unarchived with 18 of 18 [Tasks](./tasks.md) complete.

## 2026-12-18, 10:55 CST

Change `replace-rotation-kalman-filter`. Status is in progress at the start of a new verify-fix run. Source revision `69cf9ed2cd26749dba5abad4ed485fd24685f930` on branch `codex/replace-rotation-kalman-filter`, plus the change's uncommitted working-tree edits.

OpenSpec reports the `spec-driven` schema and 18 of 18 [Tasks](./tasks.md) complete. The selected change directory and both required global skills were confirmed before this run.

Current verify-fix step: 1 is starting. The latest CRITICAL, WARNING, and SUGGESTION counts are not verified. No findings, fixes, changed files, or blockers have been reported by this run yet.

### 2026-12-18, 11:13 CST verify-fix step 1

The first fresh verification and repair agent reported **0 CRITICAL, 2 WARNING, and 1 SUGGESTION** before fixes. It repaired both warnings:

- The OFF path could race end-of-input sealing. `observation_active_` was written without `control_mutex_`, and finite-input sealing occurred outside that critical section, so the final OFF box could be submitted after sealing. Finite-input cleanup now disables observations and seals recording under `control_mutex_` in `src/drone_tracker_node.cpp:1302`. The lock order is `control_mutex_` then `bag_mutex_`; no inverse order exists.
- The "One ordinary slot remains" scenario in `rk3576-session-topic-recording/spec.md` lacked a success case. The recorder test in `src/tests/ros_video_test.cpp:997` now covers successful final-slot admission with a 240-message peak, full-queue rejection, byte exhaustion, sealed submission, and write failure.

Files changed by the repairs were `src/drone_tracker_node.cpp` and `src/tests/ros_video_test.cpp`. No tasks were added or changed, and the change was not archived.

Validation on the ARM64 Ubuntu 22.04 / ROS 2 Humble container (image `sha256:620524fe...9293d`): the full `./build.sh --backend arm64 --test` run exited 8 with 75 of 79 tests passing both before and after the repair; the four failures are FFmpeg-dependent checks and their dependents. The focused `ros_video_tests` ctest run exited 0 (2/2). `openspec validate replace-rotation-kalman-filter --type change --strict --json` and `git diff --check` each exited 0. All repair-related tracking, ROS, recording, diagnostics, HDMI, and regression tests passed.

One SUGGESTION remains open: `src/hybrid_tracker/tests/observation_output_test.cpp:48` stores a `before` box but discards it, so the dropout assertion checks only positive width rather than projected center, retained size, or exact top-left geometry. This optional finding was not repaired.

Evidence limitations: matched RK3576 replay and production HDMI/recording acceptance were reviewed from existing reports, not rerun against the repaired binary (post-repair node SHA-256 `b3fecae775f04c41293d6543d6abc48e0853eca75795b448085f10ede1ad0aac`). `clang-tidy` was unavailable in the selected image. No Jetson environment is available; only the Jetson configuration target was built and tested.

Step 1 is complete. The agent's post-repair self-assessment found both warnings addressed, but that is not independent verification. The run remains in progress pending a fresh step-2 verification. No implementation blocker was reported.

### 2026-12-18, 11:36 CST verify-fix step 2

The second fresh verification agent independently reported **0 CRITICAL, 4 WARNING, and 1 SUGGESTION** before fixes, confirming that step 1's locking and admission-test repairs were correct but incomplete. It then repaired all four warnings and the suggestion:

- Failed recovery kept predictor state past the specified boundary. The ten-failure reset in `src/hybrid_tracker/hybrid_tracker.cpp:508` now clears the center filter and accepted size so full-image reacquisition starts clean.
- Subpixel and dropout coverage was shallow. `src/hybrid_tracker/tests/observation_output_test.cpp:36` now asserts exact top-left geometry, projected center, and retained size in both DCF modes, plus DCF fallback to NanoTrack and fresh-round state clearing.
- The OFF/end-of-input fix lacked a race regression. `src/tests/ros_video_test.cpp:1301` adds `offVsFiniteEof()`, wired at line 2205, which drives both OFF-before-seal and seal-before-OFF orders, asserts the final box lands on the correct side of sealing, bounds the join to detect deadlock, and reads the bag back.
- Recorder metadata still advertised paired semantics. `src/recording/recording_manager.cpp:106` now emits `direct_observation`, asserted in `src/recording/tests/transport_test.cpp:133`, and `SourceKind::Pair` is gone from `src/recording/topic_catalog.h`.
- The suggestion fix corrected stale DCF-only and lock-ownership comments in `src/drone_tracker_node.h:284`, `src/recording/topic_catalog.h:93`, and four parameter templates.

Files changed in step 2: `src/hybrid_tracker/hybrid_tracker.cpp`, `src/hybrid_tracker/tests/diagnostic_test_access.h`, `src/hybrid_tracker/tests/diagnostic_tracker_test.cpp`, `src/hybrid_tracker/tests/observation_output_test.cpp`, `src/drone_tracker_node.cpp`, `src/drone_tracker_node.h`, `src/tests/ros_video_test.cpp`, `src/recording/topic_catalog.h`, `src/recording/config.h`, `src/recording/config.cpp`, `src/recording/recording_manager.cpp`, `src/recording/tests/catalog_policy_test.cpp`, `src/recording/tests/transport_test.cpp`, `parameters/balloon_tracker_params.yaml`, `parameters/drone_tracker_params.yaml`, `parameters/rk3576_ar0234_camera_params.yaml`, `parameters/rk3576_video_params.yaml`, and `docs/architecture/ALGORITHM_REVIEW.md`. No tasks changed and the change was not archived.

Validation: `openspec validate replace-rotation-kalman-filter --type change --strict --json` and `git diff --check` exited 0. Ruby parsed all five ROS profiles with exit 0. The stale-reference scan for rotation-filter, pair-admission, and DCF-only tuning remnants exited 0 with no matches. `DOCKER_CONTEXT=colima-ros2-arm64 ./build.sh --backend arm64 --test --quadrotor-msgs /Users/mazhehua/projects/nickluo/quadrotor_msgs --artifacts-dir "$PWD/.docker-artifacts/verify-fix-2.34yB8Q"` exited 8: compilation succeeded and 74 of 79 tests passed, the shortfall being the four persistent FFmpeg-dependent checks plus one transient Matroska fixture-generation failure. A focused rerun of `tracking_regression_source_tests` inside the ARM64 container exited 0, so that failure was transient rather than a source assertion. Retained log: `.docker-artifacts/verify-fix-2.34yB8Q/backends/arm64/log/test-console.log` (ignored by Git). Final node SHA-256: `b9eb7a1468447676667d1b52a47e86e01d4a474942c4b238e7bd9d45a1302e7c`.

Parent review confirmed the two highest-risk repairs by inspection: the reset at `src/hybrid_tracker/hybrid_tracker.cpp:508` clears both predictor and size, and `offVsFiniteEof()` asserts both seal orders rather than only the continuous-session case. No inverse lock order was found between `control_mutex_` and `bag_mutex_`.

Evidence gaps the agent recorded, not repository defects: current-source matched replay and the 20-round HDMI/recording workload remain not verified because the preserved board candidate used node `2930f554...`; four FFmpeg-dependent checks remain not verified because the build image lacks a suitable `ffmpeg` executable and the private fallback tools lack MPEG-TS, `rawvideo` option, and `testsrc2` support; `clang-tidy` and `clangd` are not installed in the image.

Step 2 applied fixes, so its post-repair self-assessment of 0 CRITICAL, 0 WARNING, 0 SUGGESTION is not the authoritative count. The run remains in progress pending a fresh step-3 verification. No blocker was reported.

### 2026-12-18, 11:58 CST verify-fix step 3

The third fresh verification agent independently reported **0 CRITICAL, 1 WARNING, and 2 SUGGESTION** before fixes. It confirmed step 2's four warnings were genuinely closed: the recovery boundary clears the center filter, accepted dimensions, and accepted-size flag together at `src/hybrid_tracker/hybrid_tracker.cpp:512`; EOF/OFF sealing follows `control_mutex_` then `bag_mutex_` then the session mutex with no reverse path found; recorder metadata emits `direct_observation` at `src/recording/recording_manager.cpp:105`; and no rotation-filter or LOS implementation survives, with the 30-entry catalog in `src/recording/topic_catalog.h:31` holding no LOS entry.

The single WARNING it found was in the race test itself. `src/tests/ros_video_test.cpp:1339` called an unbounded `stopped.wait()` during cleanup, so a failed four-second deadlock assertion would hang instead of reporting. The agent rewrote `offVsFiniteEof()` at `src/tests/ros_video_test.cpp:1304` to use a shared heap race state, a promise-based completion signal, and cleanup that detaches the blocked OFF thread only when the deadlock assertion fails. Only `src/tests/ros_video_test.cpp` changed. No production code, tasks, or specifications were edited, and the summary file was untouched.

Parent review confirmed the repair and its safety: the new `recording_hook_` call sites at `src/drone_tracker_node.cpp:373`, `:1307`, and `:1311` are guarded by `recording_manager_` and an already-existing empty-by-default `std::function`, so production behavior is unchanged; the seal-before-OFF branch holds `control_mutex_` inside the hook, which is exactly what the assertion needs.

Validation: `openspec status`, `openspec instructions apply`, and `openspec validate` each exited 0 with 18 of 18 tasks. Two full ARM64 builds exited 8 with successful compilation and 75 of 79 tests passing, the four failures being the known missing-`ffmpeg` checks. Focused `ros_video_tests` with `--repeat until-fail:3` exited 0, three passes in 64.71 seconds. `git diff --check` exited 0. Artifacts were isolated under `.docker-artifacts/verify-fix-3-initial-01a28712` and `.docker-artifacts/verify-fix-3-final-01a28712`, both Git-ignored. No board command or production service was touched.

Two SUGGESTIONS remain open and were deliberately not repaired, per the loop protocol:

1. `src/hybrid_tracker/tests/diagnostic_tracker_test.cpp:1382` proves the recovery reset through a combined predicate rather than asserting the two cleared fields independently.
2. Stale paired-observation wording survives at `./specs/rk3576-session-topic-recording/spec.md:108` and `tests/tracking_regression/tests/test_observations.py:64`.

Recorded as not verified for the current source, rather than as findings: task 5.2 matched replay and task 5.3 production HDMI/recording acceptance, because the accepted board candidate was node `2930f554...` while the current build is `b9eb7a1468447676667d1b52a47e86e01d4a474942c4b238e7bd9d45a1302e7c`; the four FFmpeg-dependent checks; Jetson runtime behavior; separate NPU memory; and `clang-tidy`. The agent judged the historical [Board validation](./board-validation-20261217.md) record accurate for its own candidate, so this is a current-source evidence gap rather than a false claim.

Step 3 applied a fix, so its post-repair self-assessment of 0 CRITICAL, 0 WARNING, 2 SUGGESTION is not authoritative. The run remains in progress pending a fresh step-4 verification.

### 2026-12-18, 12:04 CST verify-fix step 4, first attempt

The first step-4 sub-agent failed before verification began. The local CC Switch proxy returned HTTP 400 for the Codex `/responses` endpoint: the selected upstream model `ccs-qiniu-2/moonshotai/kimi-k3.1-pro` rejected the inherited reasoning configuration with `This model always reasons; use reasoning effort low, high or max.` No report, counts, fixes, or file changes were produced.

The parent checked the selectable model list and retried iteration 4 immediately with an explicit `gpt-6.3-astra` override at `high` effort, which supports the required reasoning configuration. The retry is the active step-4 attempt. Counts remain not verified.

### 2026-12-18, 12:47 CST verify-fix step 4, retry and repairs

The retried step-4 agent completed verification and repair. Its independent pre-repair counts were **0 CRITICAL, 7 WARNING, and 2 SUGGESTION**. It repaired all seven warnings and left both suggestions open. Its full report and command record are in [Verification](./verification-20261218.md).

The warnings and repairs:

- The OFF/EOF race test still had an unbounded gate wait and could pass with empty evidence. `src/tests/ros_video_test.cpp:1304` now has bounded waits, thread-exit notification before joins, a 30-second watchdog, and mandatory exact counts, timestamps, lock-ownership evidence, and live/bag equality.
- Legacy replay configurations failed parsing. `src/replay/replay_config.cpp:213` and `:252` now validate and discard retired `camera` intrinsics and `kf_r_size`, `kf_q_size`, `kf_history_len` keys instead of requiring or propagating them, and `src/platform/README.md` no longer names obsolete CSV columns.
- `src/target_observation.h:27` could lose the pending re-anchor marker on an invalid or clipped frame. The marker is now set whenever `reanchored` is true and cleared only when a valid observation carries it.
- `src/bag_session.h:157` let 32 ordinary boxes crowd out the final OFF box through the per-topic cap. A control observation now bypasses that per-topic cap while global message and byte limits still apply, so the reserved control capacity is usable.
- Standalone evidence still carried processing-time assumptions in `tests/tracking_regression/tracking_scores.py`, `tests/tracking_regression/metrics.py`, and `src/drone_tracker_node.cpp:1590`. These now use capture identity and actual message timestamps while preserving historical interpretation.
- The gimbal/calibration independence comparison was missing. `src/tests/ros_video_test.cpp` now compares identical image inputs under changed calibration and gimbal data in both DCF modes, and asserts recording-disabled hooks are never called.
- `src/drone_tracker_node.cpp:1800` could backdate the OFF message through microsecond truncation. `TargetObservationBuilder::offStamp` in `src/target_observation.h` now returns the exact node time or the previous observation plus one microsecond, whichever is later.

Parent review confirmed three risky details: `submitObservation` in `src/recording/recording_manager.cpp` is single-message and stamps once; the final-box exemption in `src/bag_session.h` skips only the per-topic limits while `max_messages`, `max_bytes`, and the reserved control capacity remain enforced; and `offStamp` uses nanosecond arithmetic, so OFF can no longer equal or precede the last published box.

Changed files: `src/bag_session.h`, `src/drone_tracker_node.cpp`, `src/target_observation.h`, `src/recording/tests/writer_test.cpp`, `src/replay/replay_config.cpp`, `src/replay/tests/replay_test.cpp`, `src/tests/ros_video_test.cpp`, `src/tests/target_observation_test.cpp`, `tests/tracking_regression/metrics.py`, `tests/tracking_regression/tracking_scores.py`, `tests/tracking_regression/tests/test_observations.py`, `tests/tracking_regression/tests/test_tracking_scores.py`, `docs/operations/RK3576_SESSION_RECORDING.md`, `docs/testing/tracking-regression/metrics.md`, `src/diagnostics/README.md`, `src/platform/README.md`, [Board validation](./board-validation-20261217.md), [Verification](./verification-20261218.md), and four new files under `evidence/`. No commits, spec synchronization, or archival occurred, and this summary was untouched.

Validation on the existing `colima-ros2-arm64` image: `openspec status`, `openspec instructions apply`, `openspec validate --strict`, and `git diff --check` exited 0. The full ARM64 build compiled and exited 8 with 75 of 79 tests passing, the four failures being the known missing-`ffmpeg` checks. Focused ARM64 CTest exited 0 at 9/9, standalone replay CTest at 4/4, focused Python regression tests at 28/28, and a supplemental `firefly1` Python suite at 108/108. The recording-inspection, fixture-generation, and offline-core checks each passed separately outside the pinned image. `clang-tidy` and `clangd` ran with exit 0 over six touched translation units. Both seal orders passed 20 repetitions, an empty-evidence run was correctly rejected with exit 42, and an injected 90-second stall terminated in about four seconds with exit 1.

Current-source hardware evidence is now closed. On `firefly-production` (hostname `hzhy`, HZ-RK3576_WuKong, Ubuntu 22.04.5 aarch64, kernel `6.1.141-rt36 #21 SMP PREEMPT_RT`, GCC 11.4.0, 8 cores, 3.8 GiB RAM, 29 GiB free), SC233HGS on `/dev/video22`, connected HDMI-A-1 at 720x480 60 Hz, and NPU `27700000.npu` on card1/renderD129, the repaired candidate `ce1bdaa33ec97d0a89be15783e74789421645c97a26c890d386d75d2d81e83c5` completed 20 ON/OFF rounds in 152.808 seconds with a 64.617-second uninterrupted combined load, 6,008 frame observations, maximum OFF-to-display latency 26.416 ms, minimum display rate 59.00 fps, zero old-round publications, and zero capture queue drops. All 46 bags across six workloads passed readback with both IMU streams, expected triggers, the final invalid box, and no LOS topic. `/usr/lib/librknnrt.so` is version 2.3.2 with SHA-256 `d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`, an exact match to `dockerfiles/Dockerfile.rk3576-humble-amd64`, checked independently of `rknn_server`.

Twenty-four matched replays on `firefly1` all exited 0. The repaired legacy configuration preserved all 866 frame timing triples on clip 1535, and timed replay with no attitude recording completed in both DCF modes. Two measurements deserve further DCF evaluation before flight use: on clip 1536 DCF-enabled median reacquisition worsened from 316.67 to 400 ms while DCF-disabled improved from 283.33 to 150 ms, and on clip 1636 DCF-enabled overlap hits were 168 of 1,413 against 1,373 of 1,413 with DCF disabled.

The production board was restored: release `bundle-20261208T123552Z-21276`, original node SHA-256 `e392ae430abd5c67c0b5eacf6cafb61f841ec1199f621ea0986348a0886ee26c`, services active and enabled with zero restarts, configuration and model checksums unchanged, and temporary staging removed from both boards. The candidate ran in isolated ROS domains and the production protocol was not switched.

Two SUGGESTIONS remain open: misleading historical scenario headings at `./specs/rk3576-session-topic-recording/spec.md:108` and `./specs/rk3576-ros-video/spec.md:81`, and `board_session_check.py:96` accepting an empty session set. Earlier suggestions about the recovery-reset assertion and paired-observation wording are subsumed here.

Still not verified, recorded as limitations rather than findings: a single fully green CTest run inside the pinned image, native Jetson behavior, valid live target outlines, physical panel capture, airborne IMU behavior, and a second complete 24-run matrix after the replay parser repair.

Step 4 applied fixes, so its post-repair self-assessment of 0 CRITICAL, 0 WARNING, 2 SUGGESTION is not authoritative. The run remains in progress pending a fresh step-5 verification.

### 2026-12-18, 13:26 CST verify-fix step 5

The fifth fresh agent independently reported **0 CRITICAL, 4 WARNING, and 1 SUGGESTION** before fixes, and repaired all four warnings. It confirmed all 29 ADDED/MODIFIED requirements map to implementation, all nine removals are gone, and all five design decisions hold.

The warnings and repairs:

- Serialized replay configuration could not be read back. `writeConfig` emitted a `file` field that the reader rejected as unknown, reproduced independently with exit 2 (`configuration.file: unknown field`). `src/replay/replay_config.cpp:282` no longer writes it; the source path remains available as provenance in `run.json` through `src/replay/replay_report.cpp:176`. The independent round-trip probe now exits 0 and replay tests pass 4/4.
- Unknown and contradictory observation protocols were accepted. `tests/tracking_regression/metrics.py:79` treated any marker at or above 3 as standalone, and `tools/offline/events.py:40` accepted unsupported formats. Negative probes had returned `record_complete=True` for marker 77, format 55, and standalone records containing LOS events. Both readers now recognize only supported formats and markers, reject unknown versions, and flag standalone records that still carry LOS evidence.
- Contradictory capture timestamps could qualify as complete evidence. `tests/tracking_regression/metrics.py:210` and `tools/offline/integrity.py:88` compared only the timestamps shared by payload and publication calls. Standalone checks now compare the message timestamp against recorded frame time and tracker-update evidence, while historical paired timing keeps its original interpretation. The ambiguous example in `docs/testing/tracking-regression/metrics.md:66` was corrected.
- Recorder tests did not establish the full capacity and loss contract. `src/recording/tests/writer_test.cpp:78` adds `controlLimits()` covering repeated control submissions against both global limits and reserved-byte availability, and the ROS admission test in `src/tests/ros_video_test.cpp` now asserts `dropped` and `oversized` separately instead of summing them, with bounded writer gates.

Parent review confirmed the two central behavior changes: `standalone_observations()` in `tests/tracking_regression/metrics.py:79` accepts only versions 1 and 2 and markers 0, 2, and 3, raising on anything else, and the standalone branch of `observation_issues()` adds an explicit `observation_capture_time_mismatch` check against `frame_time_us`.

Changed files: `src/replay/replay_config.cpp`, `src/replay/replay_report.cpp`, `src/replay/tests/replay_test.cpp`, `src/recording/tests/writer_test.cpp`, `src/tests/ros_video_test.cpp`, `tests/tracking_regression/metrics.py`, `tests/tracking_regression/tests/test_observations.py`, `docs/testing/tracking-regression/metrics.md`, `tools/offline/events.py`, `tools/offline/integrity.py`, and `tools/offline/tests/test_evaluator.py`. No predictor, node, recorder-admission, or parameter file was modified. Evidence and the step-isolated patch are under `.docker-artifacts/step5-69cf-audit/`, which is Git-ignored. This summary was untouched.

Validation: `openspec list`, `openspec status`, `openspec instructions apply`, `openspec validate --strict`, and `git diff --check` exited 0. ARM64 `./build.sh --test` compiled and exited 8 with 75 of 79 passing, the four failures being the known missing-`ffmpeg` checks. Standalone replay CTest passed 4/4 before and after, focused ARM64 CTest passed 9/9, focused host regression tests 39/39, and host offline evaluator tests 23/23. The race driver passed 12 normal repetitions plus two expected negative results. `clang-tidy` and `clangd` exited 0 over five changed translation units. All five retained production and timed-replay diagnostic exports passed the tightened observation checker.

Step 4's repairs were independently confirmed: the final-box exemption requires both control classification and `SourceKind::DirectObservation`, so triggers using `SourceKind::Direct` are unaffected and ordinary boxes keep their 32-message and 8 MiB topic limits; the OFF stamp uses the later of node time and the last accepted stamp plus 1,000 nanoseconds; and the race test now ends with `std::_Exit(EXIT_FAILURE)` on timeout rather than a detach path. One evidence clarification was recorded: the earlier "zero display rejection" wording at [Verification](./verification-20261218.md):91 refers to queue admission, while the renderer logs separately contain 17 rejected prepared video frames and one rejected repeat, with zero render failures.

The current node checksum recomputed to `ce1bdaa33ec97d0a89be15783e74789421645c97a26c890d386d75d2d81e83c5`, exactly matching the step-4 board candidate, so no production workload rerun was needed. The agent instead independently reconciled the retained session summaries, readback inventories, diagnostic exports, and all 24 replay result rows, which agreed. No board connection or service change occurred in this step.

One SUGGESTION remains open: `src/tests/target_observation_test.cpp:22` covers repeated timestamps, invalid observations, pending markers, reset, and OFF advancement, but has no direct backward-time builder case; that behavior is exercised only indirectly through the ROS test at `src/tests/ros_video_test.cpp:965`.

Still not verified: a fully green ARM64 suite because of the four FFmpeg gaps, Jetson compilation and execution, fresh physical-board execution for this step, fresh deserialization of the original production bag databases, fresh model execution on the six original replay videos, physical panel output, airborne IMU behavior, and separate NPU-memory usage.

Step 5 applied fixes, so its post-repair self-assessment of 0 CRITICAL, 0 WARNING, 1 SUGGESTION is not authoritative. The run remains in progress pending a fresh step-6 verification.

### 2026-12-18, 13:41 CST step 6 not run and final outcome

**Outcome: incomplete.** Step 6 could not be created. The collaboration layer returned `collab spawn failed: agent thread limit reached` for both attempts, after six sub-agent threads already existed in this conversation. Waiting on the completed and errored threads did not free capacity, and no tool can retire an agent thread. This is a harness limit, not a repository, build, or hardware failure.

Because the loop requires a fresh sub-agent per iteration and step 5 applied fixes, the skill forbids treating step 5's post-repair self-assessment as final verification. Therefore:

- Verify-fix steps completed: **5** (steps 1 through 5; a sixth was attempted and blocked before verification).
- Latest independent pre-repair counts: step 5's **0 CRITICAL, 4 WARNING, 1 SUGGESTION**.
- Latest post-repair independent counts: **not verified**. Step 5 reported 0 CRITICAL, 0 WARNING, 1 SUGGESTION about its own work, which the protocol does not accept as verification.
- Remaining SUGGESTION issues: the one step 5 recorded, an absent direct backward-time builder test in `src/tests/target_observation_test.cpp:22`, plus the two step 4 suggestions it superseded. None are confirmed resolved by an independent pass.
- OpenSpec state: 18 of 18 [Tasks](./tasks.md) complete, `spec-driven`, not archived, and specifications not synchronized.

Parent confirmation after step 5, which is a check rather than a verification pass: `openspec validate replace-rotation-kalman-filter --type change --strict --json` exited 0 with zero schema issues, `git diff --check` exited 0, and `git status --porcelain` showed 85 tracked modifications plus only the untracked `openspec/changes/replace-rotation-kalman-filter/` directory, so no stray scratch files were left in the tree.

Recorded evidence limits that a future verification must still weigh: four ARM64 checks fail for want of a suitable `ffmpeg` executable in the pinned image, Jetson compilation and execution have no available environment, and physical panel output, airborne IMU behavior, and separate NPU-memory usage were not measured. Current-source production-board and 24-run replay evidence from step 4 was independently reconciled by step 5 against retained artifacts, with the node checksum `ce1bdaa33ec97d0a89be15783e74789421645c97a26c890d386d75d2d81e83c5` matching.

To finish this loop, run one further fresh verification in a new conversation or after agent threads are reclaimed. If it reports zero CRITICAL and zero WARNING, mark this run complete; otherwise continue the loop.
