# Tasks

## 1. Replace the tracking predictor

- [x] 1.1 Produce capture-time search and output boxes from one live `CenterKalmanFilter` in `src/hybrid_tracker/`. Retain the last accepted floating-point size, use explicit top-left conversion, and remove `RotationKalmanFilter` and its build inputs. Completion requires the same frame-time box format for both DCF settings.
- [x] 1.2 Commit center and size only after arbitration. Keep provisional NanoTrack smoothing and the divergence reset when DCF is disabled. Preserve DCF fusion and its NanoTrack fallback when enabled. Keep the detector request's frame identity and pre-update prediction together.
- [x] 1.3 Rebuild the prediction only after successful YOLO initialization or recovery. Process catch-up frames in capture order and preserve the existing eligibility to use a prediction during reacquisition. Clear all predictor state at round reset and keep failed recovery isolated.
- [x] 1.4 Exercise both DCF modes in the hybrid tracker and recovery tests. Cover subpixel box geometry, rejected jumps, a short dropout, DCF fallback, delayed YOLO comparison after image eviction, successful catch-up, and a fresh round. Confirm that changing gimbal input has no effect on a fixed measurement sequence.
- [x] 1.5 Update the algorithm review and tracker module guide. Document the accepted-measurement order, rectangle conversion, source-frame evidence, and ownership of the predictor and detector request.

## 2. Publish standalone RK3576 boxes and preserve HDMI

- [x] 2.1 Publish a single capture-time `Detection2D` from the RK3576 node and remove the LOS estimator, publisher, and tracking-only orientation history. Preserve clipping, validity, the `reanchored` marker, and the one final OFF control box.
- [x] 2.2 Cover the standalone ROS contract in the observation, video, and continuous-camera tests. Exercise publication without gimbal data, floating-point fields, duplicate or backward times, a pending re-anchor marker, round restart, and blocked-inference OFF. Assert that the node creates no LOS endpoint.
- [x] 2.3 Verify display independence with the existing HDMI presenter and telemetry tests. Show that the outline comes from the same-frame display box, vehicle IMU data still drives heading and attitude graphics, and preview continues after OFF without publishing ROS preview frames.
- [x] 2.4 Document the standalone topic, timestamp, and migration in the relevant ROS and platform guides. Identify any deployment consumer of the removed LOS endpoint before switching the production service to the new protocol.

## 3. Record the original ROS messages

- [x] 3.1 Record the exact target box offered for publication through direct single-message admission in `src/recording/` and `src/bag_session.*`. Keep the frozen catalog for retained topics and the existing sampling, storage, and session policies. Protect the final invalid box and offer it before sealing.
- [x] 3.2 Verify bag readback and admission in the recorder tests. Cover a matching live and stored box, both raw IMU topics, a one-slot ordinary admission, a full queue, sampling bypass for the final OFF box, and late results after sealing. Check that debug images retain their independent policy and the new bag has no LOS entry.
- [x] 3.3 Update the session-recording guide and packaged bag configuration. Describe the one-box sampling limit, raw IMU retention, and migration of local LOS topic overrides. Confirm the shipped profiles still load with recording enabled and disabled.

## 4. Update configurations and regression evidence

- [x] 4.1 Update RK3576 camera, video, launch, and replay settings. Preserve center-filter tuning and `enable_dcf`. Remove obsolete keys from current templates, check that legacy sequential replay inputs retain their original pacing, and verify that a retired `publish_prediction=true` override receives actionable startup guidance.
- [x] 4.2 Update RK3576 diagnostics and replay reports to identify standalone boxes and OFF separately. Test exact box values, recording and publication outcomes, and suppression evidence. Decode historical pair records under their original protocol and report unavailable values explicitly.
- [x] 4.3 Update the selection and interpretation guidance for tracking regression. Document fixture and model identity, the box metrics that can be displayed side by side, and the comparability boundary between paired and standalone runs. Confirm current RK3576 replay works with a valid timed fixture that has no gimbal recording.

## 5. Verify integrated behavior on RK3576

- [x] 5.1 Build the RK3576 target with `./build.sh --test` and run the relevant tracking, ROS, recording, diagnostics, and HDMI tests. Check that RK3576 build discovery is isolated to its SDKs. Record the source revision, software environment, commands, exit statuses, and any missing inputs.
- [x] 5.2 Replay matched RK3576 recordings with the same model files and settings apart from the planned change. Include rapid camera turns, short dropouts, scale changes, and edge targets. Run both DCF settings. Report box error where labels exist, plus crop fallback, false jumps, and reacquisition time. Identify protocol differences in side-by-side results.
- [x] 5.3 Verify continuous HDMI and recording together on the selected RK3576 board. Apply the existing production preview acceptance limits, including at least 20 ON/OFF rounds and 60 seconds of combined load, with each load run at most 180 seconds. Read the ROS bag after OFF and verify both IMU streams, the final invalid box, and no old-round publications. Check the board, OS, kernel, toolchain, memory, storage, device topology, deployment state, and NPU and display permissions. Compare the actual system `librknnrt.so` version and SHA-256 with the RK3576 SDK recipe baseline independently of `rknn_server`. Record unavailable hardware checks explicitly.

## Workflow follow-up

- Verify the implementation against the approved proposal, design, and deltas before synchronizing or archiving them. Align the target-observation capability purpose with standalone boxes when the approved specification is synchronized.
