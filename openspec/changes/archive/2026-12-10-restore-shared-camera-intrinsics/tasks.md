# Tasks

## 1. Portable calibration calculation

- [x] 1.1 Provide one SDK-independent intrinsics resolver under `src/` with optional per-axis focal overrides, double-precision physical derivation, calculated image center, provenance, and input/result validation; confirm the former platform-specific formulas can be replaced by calls to this helper.
- [x] 1.2 Cover the resolver with portable tests registered in CMake; verify native and unequal scaling, lens changes, partial overrides, preserved explicit values, odd dimensions, invalid overrides, invalid used physical inputs, unused placeholders, and nonfinite calculated results.

## 2. ROS startup and geometry consumers

- [x] 2.1 Resolve shared startup calibration in `src/drone_tracker_node.*`, including override presence, explicit recording-camera physical inputs for video derivation, legacy `camera.cx/cy` migration errors, and restart guards on both platforms; verify the obsolete four-value validation and Jetson-only formula blocks are removed.
- [x] 2.2 Give prediction and RK3576 line-of-sight output one confirmed result in `src/drone_tracker_node.cpp`; resolve native RK3576 camera geometry before recorder identity construction, verify reported dimensions afterward, and reject failed or mismatched size queries before capture starts.
- [x] 2.3 Exercise both ROS compile paths in `src/tests/ros_video_test.cpp` and `src/tests/jetson_config_test.cpp`; verify omitted/partial focal configuration, explicit-invalid errors, calculated centers, consumer agreement, runtime rejection, and cleanup after failed image-size queries or native mismatch.

## 3. Effective evidence and regression compatibility

- [x] 3.1 Preserve finite effective `camera.fx/fy/cx/cy` and per-axis provenance in recording and enabled diagnostic identities in `src/drone_tracker_node.*`; verify each effective key occurs once and no absent-value placeholder replaces a resolved focal value.
- [x] 3.2 Preserve recorded calibration when preparing and running ROS regression in `tests/tracking_regression/prepare_fixture.py` and `main.cpp`; accept finite round-trip numeric notation, verify legacy centers against prepared input size before omitting their runtime overrides, and reject incompatible off-center geometry without changing frozen evidence.
- [x] 3.3 Verify evidence compatibility with injected native-camera identity tests and regression tests; cover derived numeric values, scientific notation when emitted, valid centered historical metadata, off-center rejection, and absence of provenance fields from forwarded ROS parameters.
- [x] 3.4 Document effective calibration and legacy-center migration in the relevant recording/platform and regression guides; verify their examples preserve standalone replay's explicit format and distinguish configuration intent from effective metadata.

## 4. Parameter templates and user guidance

- [x] 4.1 Enable physical derivation by default in the three RK3576 ROS parameter templates under `parameters/`; comment out focal overrides, remove center entries, expose intentional video physical-input placeholders, update obsolete comments, and retain valid ROS YAML mappings.
- [x] 4.2 Explain physical units, reference versus delivered dimensions, focal overrides, center calculation, restart requirements, and rollback in `parameters/README.md`, affected launch descriptions, and platform documentation; verify examples match the shared resolver and existing Jetson physical profiles remain supported.
- [x] 4.3 Validate template loading through relevant YAML/ROS configuration tests; verify camera templates derive, the unfilled video template fails clearly, valid video physical inputs work, and `parameters/replay_fp16.yaml`, `parameters/replay_int8.yaml`, the standalone replay parser, and historical evidence remain unchanged.

## 5. Integrated validation and retained evidence

- [x] 5.1 Build through the supported Docker workflow and run relevant portable, ROS video/camera, observation, initialization-cleanup, Jetson configuration, and regression fixture checks; retain commands and actual exit statuses and resolve failures caused by the change.
- [x] 5.2 Run targeted checks on `ssh firefly` after identifying its live board, sensor/media topology, devices, deployment state, permissions, models, and system RKNN Runtime; use a supported identified camera or local MJPEG input for startup/ON/OFF, and record any unavailable camera, recording, Jetson, or production-board checks explicitly as skipped.
- [x] 5.3 Deliver a retained `validation.md` and necessary small raw evidence within this change with source revision and patch identity, platform/toolchain inventory, model/input/configuration identities, runtime path/version/checksum comparison, commands, exits, and evidence limitations; confirm testing-board results do not claim production acceptance or measured optical accuracy.

## Workflow follow-up

- Run the requested verify-fix loop for this exact change until verification reports zero CRITICAL and zero WARNING issues.
- Synchronize the specification deltas and archive this change after successful verification.
- Stage only related files, generate a Conventional Commit message, commit under the user's explicit no-confirmation authorization, and push `rk3576` to `upstream`.
