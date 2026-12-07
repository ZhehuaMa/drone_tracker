# Tasks

## 1. Target-box marker

- [x] 1.1 Add `pending_reanchor_` state and two-value `Detection2D.id` behavior to `src/target_observation.h`. The implementation must set the pending marker only for a valid box with `reset_los=true`, preserve it across duplicate-time suppression, consume it on the next valid box, and clear it in `reset()`.
- [x] 1.2 Extend `src/tests/target_observation_test.cpp` with cases for initialization/re-anchor marking, one-box marker lifetime, empty `id` on invalid observations, duplicate-time marker persistence, invalid observation without consuming the marker, and round-reset clearing. Verify the cases map to every scenario in `specs/target-observations/spec.md`.
- [x] 1.3 Run the focused unit test `target_observation_tests` and verify all added and existing assertions pass.

## 2. ROS transport behavior

- [x] 2.1 Inspect the paired-endpoint fixture in `src/tests/ros_video_test.cpp`; add assertions that a valid initialized/re-anchored box can carry `id = "reanchored"`, the next ordinary box carries `id = ""`, and invalid/OFF boxes carry `id = ""` while retaining empty `frame_id`. If the existing fixture cannot observe all cases without a materially slower scenario, record the omitted cases and reasons in the change validation notes.
- [x] 2.2 Run the paired-endpoint portion of `ros_video_tests` and verify bbox/LOS counts, timestamps, QoS, and marker assertions pass.

## 3. Documentation

- [x] 3.1 Update the RK3576 paired-observation section of `src/platform/README.md` with the exact `Detection2D.id` values, one-valid-box lifetime, invalid/OFF behavior, duplicate-time persistence, round-reset clearing, and unchanged `/fpv/target_los` contract.
- [x] 3.2 Update the LOS observation discussion in `docs/architecture/ALGORITHM_REVIEW.md` to explain that `reset_los` marks the first valid publishable box as `reanchored` and that invalid boxes never carry the marker. Verify the text distinguishes tracker initialization/re-anchor from ordinary detection confirmation and pose-generation rate reset.

## 4. Change validation

- [x] 4.1 Run `openspec validate mark-reanchored-target-observations --strict` and resolve all validation errors and warnings.
- [x] 4.2 Run the existing Docker-based RK3576 build workflow with tests and verify `target_observation_tests` and the relevant `ros_video_tests` cases pass. Record the source revision, build identity, commands, exit statuses, and any tests skipped because fixtures were unavailable.

## Workflow follow-up

- Archive the change after implementation and validation are complete.
- Verify that the archived `target-observations` specification contains the added re-anchor marker requirements.
