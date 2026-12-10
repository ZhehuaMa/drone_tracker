# Verification step 2: restore-shared-camera-intrinsics

Reviewed on 2026-12-10 (Asia/Shanghai). This fresh verification assesses the
current tree after the test-only fix recorded in [step 1](./verification-step1.md).
No implementation or test changes were needed in this step.

## Summary scorecard

| Dimension | Result |
|---|---|
| Completeness | 15/15 tracked tasks complete; all 11 ADDED/MODIFIED requirements have implementation evidence |
| Correctness | 11/11 requirements mapped; all 33 scenarios have implementation and test coverage |
| Coherence | All six design decisions followed; portable calculation and immutable startup ownership preserve platform boundaries |

Final counts: **CRITICAL 0, WARNING 0, SUGGESTION 0**.

All six schema verification checks ran: task completion, specification coverage,
requirement implementation mapping, scenario coverage, design adherence, and
code pattern consistency. No schema check was skipped or partially verified.
There are no REMOVED or RENAMED requirement blocks.

## Prior finding and independent checks

The retained Jetson scenario requires rejection of `recording.enabled=true`.
The current negative case in `src/tests/jetson_config_test.cpp:63` supplies that
setting to the Jetson compile path and requires the specific existing rejection
message. The production branch remains at `src/drone_tracker_node.cpp:954`.
This covers the sole warning from step 1.

The focused Docker build/checks retained in
[verify-step1-build.txt](./evidence/verify-step1-build.txt) show both selected
CTests passing (`camera_intrinsics_tests`, `jetson_config_tests`, 2/2), plus the
mandatory native resource-limit check (1/1). The command exited 0. Only the
Jetson test changed after the original full suite; the full 75-test and board
runs therefore remain evidence for the unchanged production implementation.

Independent checks in this step:

| Check | Result |
|---|---|
| `openspec status` and `openspec instructions apply` for this exact change | All four planning artifacts exist; 15/15 tasks; `all_done` |
| `sha256sum -c openspec/changes/restore-shared-camera-intrinsics/evidence/implementation-inputs-step1.sha256` | Exit 0; all 24 changed/new implementation, test, configuration, and documentation files match |
| C++17 portable test compile with `-Wall -Wextra -Werror`, followed by the resulting executable | Exit 0; resolver cases pass independently |
| `openspec validate restore-shared-camera-intrinsics` | Exit 0; the same three existing MODIFIED-requirement length advisories are reported |
| `git diff --check` | Exit 0 |
| Diff inspection for standalone replay YAML, parser, and historical archive | No changes |

The current manifest SHA-256 is
`02ad9c7658e76b88cf03a749c13931846c5bb0615ebf808e3f08855530f76351`.
Independent inspection of the installed production node confirms SHA-256
`2dc4fadb65cc5258f0c21995a43859a9fc73d249f2adc1d0857f54e4e9d448ac`,
matching the [testing-board validation](./validation.md). Source and binary
identity remain consistent with the original board runs and test-only follow-up.

## Requirement implementation mapping

| ADDED/MODIFIED requirement | Implementation evidence | Test evidence |
|---|---|---|
| Focal overrides take precedence independently | `src/camera_intrinsics.h:24`; override presence in `src/drone_tracker_node.cpp:922` | Portable partial/invalid cases; `calibrationConfiguration`; Jetson configuration cases |
| Physical focal calculation uses delivered dimensions | `src/camera_intrinsics.h:35`; actual size query in `src/drone_tracker_node.cpp:1055` | Native/lens-change/unequal-scaling portable cases; three live camera checks and odd-sized video evidence |
| Calculation inputs fail clearly when unusable | Positive/finite checks in `src/camera_intrinsics.h`; source-size and native-match checks in node setup | Portable invalid inputs/results; ROS and Jetson failed-size cleanup; explicit native mismatch |
| ROS video derivation describes the recording camera | Explicit four-field override check in `src/drone_tracker_node.cpp:930` | `calibrationConfiguration`, Jetson explicit physical video configuration, unfilled video template case |
| ROS image center always comes from delivered resolution | `src/camera_intrinsics.h:51`; removed-center override rejection in `src/drone_tracker_node.h:101` | Odd-size portable/board-video cases; Jetson retired-center rejection; no standalone replay diff |
| Effective calibration metadata is reproducible | `intrinsicsMetadata` in `src/drone_tracker_node.cpp:869`; recording snapshot at line 1027; diagnostic snapshot at line 74 | `derivedTemplatesAndIdentity` checks exact values and unique keys; fixture exponent/provenance test |
| ROS templates default to physical derivation | Three changed RK3576 ROS YAML templates; `parameters/README.md:32` | `derivedTemplatesAndIdentity` loads camera templates and rejects unfinished video placeholders |
| Calibration remains fixed after startup | Shared restart guard in `src/drone_tracker_node.cpp:147`; resolved values feed LOS at line 1068 and prediction at line 1116 | Runtime geometry rejection in both compile paths; LOS direction assertion in `calibrationConfiguration` |
| Camera entry and fixed configuration | `DroneTrackerNode::setup`, existing source/factory contracts and recording/lifecycle boundaries | `cameraContracts`, `independentCameraRecording`, continuous-camera tests, added Jetson rejection case |
| Explicit video intrinsics and startup configuration | Shared resolution in node setup; unchanged launch path-only override | Configuration/physical-video tests, runtime clock rejection, unchanged explicit focal checks |
| Observation startup geometry matches actual pixels | One resolved value object supplies prediction and LOS; actual frames determine clipping | Derived LOS assertion, explicit focal/HDMI tests, invalid tau and runtime observation configuration tests |

## Scenario coverage

The following grouping covers all 33 scenarios without treating retained camera
or recording rules as new hardware acceptance claims.

| Delta / scenario group | Count | Coverage |
|---|---:|---|
| Independent calibrated axis; explicit invalid override | 2 | Portable partial/invalid cases; RK3576 and Jetson configuration tests |
| Native lens replacement; unequal resize ratios | 2 | Portable calculation cases; retained camera lens4/lens8 and video checks |
| Invalid physical input; valid overrides with unused placeholders | 2 | Portable rejection and placeholder cases; explicit video overrides |
| Video without explicit recording-camera geometry | 1 | `calibrationConfiguration` missing-physical-input case |
| Odd delivered size; retired center parameter | 2 | Portable odd-size case, 641x479 board video, Jetson center migration cases |
| Derived recording metadata | 1 | Injected native recording identity, round-trip fixture/provenance test |
| Camera template derivation | 1 | Both real YAML camera templates loaded in `derivedTemplatesAndIdentity` |
| Runtime lens update | 1 | RK3576 and Jetson restart-guidance tests |
| Camera software mode and multi-digit device shorthand | 2 | `cameraContracts` checks source type/path, mode/rate mapping and startup lifecycle |
| Simulated focal overrides before calibration | 1 | Explicit focal preservation and calculated-center tests; metadata/docs identify approximate geometry |
| ROS bag request; runtime trigger-rate change | 2 | Camera bag lifecycle and runtime guard assertions in `cameraContracts` |
| SC233HGS continuous mode; software-trigger rejection; runtime sensor change | 3 | Existing SC233HGS mapping, unsupported-mode, and fixed-sensor cases |
| Independent recording request, runtime period change, unsupported camera/video input | 3 | `independentCameraRecording` and recording runtime guard cases |
| Jetson independent-recording rejection | 1 | New focused negative case at `src/tests/jetson_config_test.cpp:63` |
| AR0234 continuous preview | 1 | Existing continuous-camera lifecycle/ON-OFF tests, with software capture mapping |
| Camera physical focal values replace static examples | 1 | Native portable/template cases and retained live camera numerical checks |
| Video explicit focals, invalid/missing fields, clock change, physical recording geometry | 4 | `configuration`, `calibrationConfiguration`, Jetson physical-video configuration, board video evidence |
| Observation explicit values independent of HDMI; invalid/runtime observation settings; shared derived calibration | 3 | Existing observation configuration/HDMI assertions and new resolved LOS calculation assertion |
| **Total** | **33** | **All covered** |

## Design adherence and scope

The [proposal](./proposal.md), [design](./design.md), [tasks](./tasks.md), and all
four deltas were read from disk. The helper has no ROS or hardware SDK dependency.
Both compile paths use it, and both compute centers from delivered dimensions.
Native RK3576 camera resolution precedes the immutable recorder identity snapshot
and is checked against the source afterward. Other inputs resolve after the
source-size query. Prediction and LOS consume the confirmed result. No capture
queue, recording worker, model, SDK, or device-buffer ownership change was added.

Recording snapshots omit unresolved focal placeholders before adding one copy
of each effective intrinsic. The shared metadata helper also feeds diagnostics.
Regression accepts finite round-trip notation, excludes provenance from ROS
overrides, validates retained center geometry, and rejects incompatible
historical off-center values. Standalone replay keeps its explicit format.
The templates, launch descriptions, and user documentation explain units,
resizing assumptions, restart requirements, and rollback.

The retained [validation report](./validation.md) preserves source/model/input/
configuration/runtime identities, failed initial fixture/controller attempts,
corrected passes, and testing-board cleanup. The report does not claim a
confirmed physical sensor model, measured optical calibration, production
SC233HGS acceptance, or Jetson hardware/full hardware-SDK validation. Unavailable
lint/language-server tools are also disclosed. Those are explicit limits of the
implementation validation, not skipped schema verification checks.

The three existing OpenSpec requirement-length advisories remain separate from
these verification issue counts. Preserved existing policies were not trimmed
or split solely to eliminate an advisory.

## Issues and final assessment

- CRITICAL: 0.
- WARNING: 0.
- SUGGESTION: 0.
- Fixes in this step: none.
- Blockers: none.

All checks passed. Ready for archive.
