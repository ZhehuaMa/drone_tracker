# Proposal

## Why

A MISSION-side subscriber derives target line-of-sight motion from `/fpv/target_bbox`. A YOLO pull-back can move the box abruptly even though the physical target did not jump. Without an explicit marker, that subscriber treats the pull-back as target motion and can inject a false rate into its own filter.

The change adds an event marker to the existing box message. For example, after a successful pull-back from an old predicted box to a new detector box, the first valid published box carries `id = "reanchored"`. The next ordinary tracking box returns to `id = ""`, telling the subscriber to resume normal rate filtering.

## What Changes

- Set `vision_msgs/msg/Detection2D.id` on `/fpv/target_bbox` to `"reanchored"` for the first valid publishable box after successful tracker initialization or re-anchor.
- Keep `id` empty for every ordinary tracking box and for every invalid or no-target observation.
- Preserve the existing empty `frame_id` rules for invalid observations and OFF notifications.
- Keep a pending re-anchor marker across a duplicate-time suppressed observation so the next valid publishable box still receives `"reanchored"`.
- Continue publishing `/fpv/target_los` unchanged in topic, type, QoS, fields, paired timestamp, and rate-reset behavior.
- Document that `id` is a transient observation event, not a persistent target identity.

This is not a ROS message-definition change. `Detection2D.id` already exists; only the values produced on RK3576 change.

## Capabilities

### New Capabilities

- None.

### Modified Capabilities

- `target-observations`: define the `Detection2D.id` values on `/fpv/target_bbox`, their lifetime, and the distinction between valid target boxes and invalid/no-target observations.

## Impact

- Implementation focuses on `src/target_observation.h`, which builds the paired box and LOS messages.
- Unit coverage belongs in `src/tests/target_observation_test.cpp`; focused ROS integration coverage can use the existing observation fixtures in `src/tests/ros_video_test.cpp`.
- Documentation should update the RK3576 paired-observation contract and algorithm review.
- No changes are expected to `/fpv/target_los`, QoS, parameters, launch files, topic recording, or ROS message definitions. Recording already retains complete observation payloads.
