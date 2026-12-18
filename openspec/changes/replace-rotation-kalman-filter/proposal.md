# Proposal

## Why

RK3576 needs only a target box for this deployment, but recording currently handles every box together with a line-of-sight message. Box prediction also depends on gimbal orientation when it is available. A single image-based predictor and a standalone box message simplify tracking and recording.

## What Changes

- Replace `RotationKalmanFilter` with one live `CenterKalmanFilter` per tracker. It projects the center in image pixels and pairs it with the last accepted width and height. The resulting box serves YOLO search, jump checks, and target-box publication.
- Support both settings of `tracker.enable_dcf`. The discriminative correlation filter (DCF) is an optional image-based center tracker. With DCF off, smooth the NanoTrack center. With DCF on, retain the DCF/NanoTrack result and update the predictor after the tracker accepts the box.
- **BREAKING** Remove RK3576 line-of-sight calculation, `/fpv/target_los` publication, and pose-timed box publication. Publish `/fpv/target_bbox` at frame capture time. Preserve its message type, box validity, re-anchor marker, and final OFF notification.
- Record the exact published box as one ROS bag entry. Keep the recording sessions, sampling policy, and raw messages on `/fpv/gimbal`, `/mavros/imu/data`, and the other retained topics.
- Keep the HDMI target outline, continuous preview, and vehicle IMU telemetry. Run validation on RK3576 with both DCF settings.

For example, a frame captured at 10.000 s can yield a valid predicted box from recent image measurements even when NanoTrack briefly misses the target. Previously, the recorder offered a box and a line-of-sight message together. The new path publishes and offers one box stamped 10.000 s. A gimbal message received during the same session is still eligible for recording at its own source timestamp.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `detection-tracking-arbitration` covers capture-time prediction, measurement acceptance, and recovery with both DCF settings.
- `target-observations` defines standalone RK3576 box publication, time, validity, and round-end behavior.
- `rk3576-session-topic-recording` defines single-box admission, sampling, and protection of the final invalid box.
- `rk3576-ros-camera` aligns the camera interface with standalone capture-time box publication.
- `rk3576-ros-video` aligns the video interface with standalone capture-time box publication and recording.
- `rk3576-continuous-hdmi-stream` updates the round-ending observation while retaining continuous preview and the same-frame target outline.
- `camera-intrinsics` separates the retained startup calibration contract from the image-space predictor.
- `rk3576-tracking-regression` records standalone box evidence and identifies differences from historical paired observations.

## Impact

The shared tracking core, RK3576 ROS node, direct bag recording, replay settings, diagnostics, and shipped configuration are affected. Consumers of the removed ROS topic or pose-time mode need a migration. The predictor follows observed pixel motion, so fast camera turns can shift the target outside its predicted crop before the next accepted measurement. The deployment and all build, replay, and hardware acceptance tasks in this change target RK3576.
