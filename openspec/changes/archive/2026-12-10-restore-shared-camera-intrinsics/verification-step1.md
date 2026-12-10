# Verification step 1: restore-shared-camera-intrinsics

Reviewed on 2026-12-10 (Asia/Shanghai). This is the initial verification result,
followed by the fixes performed in this step. It does not infer a clean
post-fix verification; a fresh step must verify the resulting tree.

## Initial scorecard

| Dimension | Result |
|---|---|
| Completeness | 15/15 tracked tasks complete; all 11 ADDED/MODIFIED requirements have implementation evidence |
| Correctness | 11/11 requirements mapped; 32/33 scenarios covered, with one missing test below |
| Coherence | The six design decisions are followed; portable calculation and immutable startup ownership match existing platform boundaries |

Initial counts: **CRITICAL 0, WARNING 1, SUGGESTION 0**.
There are no REMOVED or RENAMED requirements. All six schema verification
checks ran: task completion, spec coverage, requirement mapping, scenario
coverage, design adherence, and code pattern consistency.

## Initial finding

**WARNING: Retained Jetson independent-recording rejection lacks a configuration test.**
The camera delta retains the scenario “Jetson 输入行为保留”: Jetson must reject
`recording.enabled=true`. The rejection is present in `src/drone_tracker_node.cpp:954`,
but `src/tests/jetson_config_test.cpp` had no test for it. Add a focused negative
configuration case to that already modified compile-path test. This is retained
behavior inside this change's MODIFIED camera requirement, not a request to
expand recording capabilities.

## Requirement and scenario evidence

| Requirement group | Implementation and scenario evidence |
|---|---|
| Independent focal overrides; physical formula; validation | `src/camera_intrinsics.h:24`; `src/tests/camera_intrinsics_test.cpp:27`; `src/tests/jetson_config_test.cpp:63`; `src/tests/ros_video_test.cpp:395` |
| Explicit recording-camera geometry for video | `src/drone_tracker_node.cpp:930`; `src/tests/ros_video_test.cpp:441`; `src/tests/jetson_config_test.cpp:63` |
| Image-center calculation and retired ROS inputs | `src/camera_intrinsics.h:55`; `src/drone_tracker_node.h:101`; odd-size portable/board-video cases and invalid-center Jetson cases |
| Effective calibration and provenance | `src/drone_tracker_node.cpp:869`; recording snapshot at `src/drone_tracker_node.cpp:1027`; `src/tests/ros_video_test.cpp:947`; `tests/tracking_regression/tests/test_fixture.py:12` |
| Camera template derivation and unfinished video placeholders | three RK3576 ROS YAML files under `parameters/`; `src/tests/ros_video_test.cpp:947`; `parameters/README.md:32` |
| Fixed startup calibration and shared consumers | runtime guard at `src/drone_tracker_node.cpp:147`; LOS construction at `src/drone_tracker_node.cpp:1070`; predictor assignment at `src/drone_tracker_node.cpp:1116`; runtime/LOS tests at `src/tests/ros_video_test.cpp:395` |
| Modified camera entry, modes, model/device rules and recording/preview lifecycle | `DroneTrackerNode::setup`; `cameraContracts`, `independentCameraRecording`, continuous-preview cases in `src/tests/ros_video_test.cpp`; retained Jetson case is the single finding above |
| Modified ROS video startup geometry | `src/drone_tracker_node.cpp:930`; `calibrationConfiguration`, `configuration`, `derivedTemplatesAndIdentity`; both Jetson and RK3576 tests |
| Modified observation geometry | one confirmed `cam_intrinsics_` feeds predictor and LOS; `losYaw` assertion in `calibrationConfiguration`; existing observation, OSD-size, invalid-tau and runtime-parameter tests |

The [proposal](./proposal.md), [design](./design.md), [tasks](./tasks.md), and all
four specification deltas were read. The unchanged standalone replay YAML,
parser, and historical archive have no implementation diff. SDK types and
recording/capture threads were not added to the resolver.

## Validation reviewed

- The retained [validation report](./validation.md) and final build console show
  the supported Docker ARM64 build, 75/75 CTests, native resource-limit 1/1,
  and 104 Python regression tests passing.
- `sha256sum -c evidence/implementation-inputs.sha256`, run from the repository
  root using the change's manifest path, verified all 24 changed/new source,
  test, configuration, and documentation files (exit 0).
- `git diff --check` passed (exit 0).
- Retained board logs/configurations/controllers show three live MVCAM camera
  runs and one 641x479 video run with matching binary identity and exit 0.
  The report correctly keeps testing-board evidence separate from production,
  actual sensor silicon, measured pixel pitch, and optical accuracy.
- Strict OpenSpec validation's three inherited long-requirement advisories are
  not new implementation findings. Existing policies and scenarios are preserved.

Production/SC233HGS hardware, Jetson hardware/full hardware-SDK build, optical
calibration, and unavailable lint/language-server tools remain explicit limits
of the implementation validation. They do not leave an applicable schema
verification check unexamined: portable/injected tests and source mapping cover
this scoped behavior, while the unavailable platform acceptance is not claimed.

## Fix outcome

The focused Jetson rejection case was added at `src/tests/jetson_config_test.cpp:63`
under reopened task 2.3. The repository Docker build policy rebuilt successfully
and selected `camera_intrinsics_tests` and `jetson_config_tests`; both passed
(2/2), along with the mandatory native resource-limit check (1/1). Command
exit was 0. `git diff --check` also passed.

Only the Jetson configuration test changed. The original source manifest and
full-suite/board evidence remain intact; the new
[current manifest](./evidence/implementation-inputs-step1.sha256) records the
resulting test tree. The production node hash is unchanged. Detailed command,
exits, and scope are appended to [validation.md](./validation.md), with raw output
in [verify-step1-build.txt](./evidence/verify-step1-build.txt).

Initial verification counts remain **0 CRITICAL / 1 WARNING / 0 SUGGESTION**.
The warning was fixed and the affected tests passed; this is not a new independent
verification verdict. The parent loop must run a fresh verification step before
accepting zero findings. No blocker remains in this step.
