# Tasks

## 1. Recording startup defaults

- [x] 1.1 Make the application request 90 Mbps when no startup value is supplied. Use one shared C++ default in `src/platform/camera_recording.h` and `src/drone_tracker_node.h`. Confirm both paths resolve to `90000000` bit/s and still use the existing parameter-loading path.
- [x] 1.2 Make template-based startup request the same target. Set `recording.bitrate_bps` to `90000000` in `parameters/rk3576_sc233hgs_production_params.yaml` and `parameters/rk3576_ar0234_camera_params.yaml`. Confirm the values selected by the existing camera launch and packaging entry points and the templates' existing enablement choices.
- [x] 1.3 Verify startup defaults and override precedence. Update the existing recording checks in `src/tests/ros_video_test.cpp` to assert `90000000` bit/s when no value is supplied and `12000000` bit/s when supplied at startup. Confirm the recording configuration regression passes.

## 2. Operator documentation

- [x] 2.1 Document the new target and its storage impact in `src/platform/rk3576/recording/README.md` and identify the startup parameter in `parameters/README.md`. Verify the default example uses `90000000`, the nominal estimate is 40.5 GB per hour, and any retained 12 Mbps encoder-probe examples are identified as explicit experimental settings.

## 3. Integration validation

- [x] 3.1 Verify the configuration and ROS regression together with the supported RK3576 Docker workflow. Run `./build.sh --test --quadrotor-msgs <quadrotor-msgs-source>` and record the source revision, platform, fixture scope, command and exit status. Identify hardware checks separately from simulated-camera results.

## Workflow follow-up

- Sync the camera-recording delta and archive the change after verification.
