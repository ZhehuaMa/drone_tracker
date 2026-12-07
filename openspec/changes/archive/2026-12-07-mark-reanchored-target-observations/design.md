# Design

## Context

RK3576 already builds `/fpv/target_bbox` and `/fpv/target_los` together. The current builder clears the LOS rate history when the tracker asks for a reset, but it never populates `Detection2D.id`; consequently, a box-only consumer cannot distinguish a YOLO pull-back from normal target motion. The intended outcome is an existing-field event marker that survives the rare duplicate-time suppression case and is absent from invalid observations.

The current implementation is in `src/target_observation.h:26`. It validates the box, resets rate history when requested, suppresses non-increasing timestamps at `src/target_observation.h:35`, and publishes paired messages through `src/drone_tracker_node.cpp:1648`. The Jetson branch uses `Detection2D.id = reset_los ? "reanchored" : ""`, but it does not retain the marker when a duplicate-time update is suppressed.

## Goals / Non-Goals

**Goals:**

- Produce exactly `id = ""` or `id = "reanchored"` on RK3576.
- Preserve the marker until the first valid target observation that can actually be published.
- Keep invalid observations, OFF notifications, and `/fpv/target_los` unchanged.
- Clear builder-held marker state when a new tracking round resets observations.

**Non-Goals:**

- Do not add a ROS message field, custom message, or additional topic.
- Do not change target initialization, re-anchor arbitration, LOS calculation, QoS, parameters, or recording policy.
- Do not make `id` a durable target identifier or encode target identity in it.

## Decisions

### 1. Reuse the existing `Detection2D.id` field

Use `"reanchored"` as a one-box event marker and `""` for all other observations. The field already exists on `Detection2D`, so no ROS interface schema changes and existing subscribers continue to parse the message. This matches the Jetson branch and allows the box-only MISSION consumer to reset its own filter without subscribing to `/fpv/target_los`.

Rejected alternatives: adding a custom message field would break or extend the interface unnecessarily, and adding a separate event topic would introduce ordering and pairing problems. The practical consequence is that `id` is documented as transient event state, not a persistent object identity.

### 2. Keep pending re-anchor state in the observation builder

Add a private `pending_reanchor_` state to `TargetObservationBuilder`. When `reset_los` is true and the current box is valid, set the pending flag and reset the LOS estimator before the duplicate-time check. On duplicate or backward time, return without publishing but do not clear the flag. On the next valid target observation, set `detection.id = "reanchored"` and clear the flag.

This location is important because the builder owns the repeated-time publication guard. Keeping the flag there avoids changing the tracker output contract or accidentally extending a one-shot `reset_los` request into later updates. A concrete sequence is:

1. Publish a valid observation at reference time 10.000 seconds.
2. A successful re-anchor also selects reference time 10.000 seconds. The builder resets LOS rates, sets the pending marker, suppresses the duplicate pair, and publishes nothing.
3. An invalid or no-target observation at 10.001 seconds publishes `frame_id = ""` and `id = ""`; it does not consume the pending marker.
4. A valid target observation at 10.002 seconds publishes `id = "reanchored"`, zero LOS angular rates, and consumes the marker.

### 3. Consume the marker only for valid target boxes

Set and consume the pending marker only around valid, finite, positive-area target boxes. Invalid boxes and OFF notifications keep both `frame_id` and `id` empty. A valid box may still have invalid LOS when camera orientation is missing or invalid; it should still consume the marker because the box-only consumer needs the re-anchor event.

Rejected alternative: consuming the marker on every constructed message would erase it during a no-target interval. The practical consequence is that the marker remains available for the next valid target box in the same round.

### 4. Keep `/fpv/target_los` unchanged

Do not add an event marker to LOS. `geometry_msgs/msg/TwistStamped` has no natural marker field, and its existing rate-reset behavior already gives LOS consumers zero angular rates after re-anchor. The box marker is specifically for consumers that derive rates from box positions themselves.

Rejected alternatives: repurposing a LOS header field would confuse coordinate-frame semantics, and a custom LOS message would add schema and migration work. The practical consequence is that LOS topic, type, fields, timestamp pairing, validity rules, and QoS remain unchanged.

### 5. Treat the Jetson implementation as a baseline, not byte-for-byte behavior

The Jetson branch already uses the two `id` values, but loses the marker when a re-anchor is suppressed as a duplicate. RK3576 should retain the pending marker and clear it on `TargetObservationBuilder::reset()`. The pose-generation path should continue to call only LOS rate reset; it must not set or clear the re-anchor marker.

Rejected alternative: copying the Jetson logic exactly would be simpler but would leave the documented “first valid publishable box” intent unmet in the duplicate-time edge case. The practical consequence is a small amount of additional builder state and focused tests.

## Risks / Trade-offs

- [A downstream consumer misreads `reanchored` as target identity] → Document that it is a transient one-box event and that the only producer values are `""` and `"reanchored"`.
- [The pending marker leaks across rounds] → Clear it in the existing round reset path and add a regression test.
- [A valid box has invalid LOS but receives the marker] → This is intentional: the marker describes the target-box event, not LOS validity.
- [The marker changes payload size slightly during recording] → The recorder already accounts for `Detection2D.id` string storage and records complete payloads; no recording-policy change is needed.

## Migration Plan

1. Add builder state and the two-value `id` behavior.
2. Extend the existing target-observation unit test with initialization, one-box lifetime, invalid observation, duplicate-time persistence, and round-reset cases.
3. Add a focused ROS transport assertion only if the existing paired-endpoint fixture can observe a marked box without creating a new slow scenario.
4. Update the paired-observation documentation and algorithm review.
5. Run OpenSpec validation and the focused native tests through the existing Docker-based build workflow.

Rollback is a source-level revert of the marker behavior. No message schema, stored-bag migration, configuration migration, or topic contract change is required.
