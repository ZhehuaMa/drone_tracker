# Design

## Context

The tracker currently uses two filters. One smooths the NanoTrack center when the optional image-based discriminative correlation filter (DCF) is off. The other predicts the full box using image measurements and gimbal orientation. It influences where YOLO searches, which large jumps are accepted, and the box sent to ROS. The node separately uses camera orientation to produce target line of sight and submits both messages to the recorder together. The change replaces that path with one image-space predictor and one ROS box. HDMI retains its own vehicle orientation feed. See [the proposal](proposal.md) for scope.

## Goals / Non-Goals

**Goals**

- Keep one accepted motion state and one source of predicted boxes. Retain DCF as an optional measurement source.
- Keep frame association across asynchronous YOLO, recovery, HDMI, ROS publication, and bag recording.
- Scope build and acceptance evidence to the deployed RK3576 version.

**Non-Goals**

- Detector and NanoTrack model or preprocessing changes.
- Changes to HDMI layout, vehicle telemetry, camera-video recording, or detector queue policy.
- Recreating the camera-rotation compensation or size estimates in a different filter.

## Decisions

### 1. Track center motion and retain the accepted size

`HybridTracker` owns one live `CenterKalmanFilter`. It estimates position and velocity in image pixels. Store the last accepted floating-point width and height separately. This is sufficient to construct a search and output box during short measurement gaps. A second box filter would retain duplicate motion state, and reusing the last box without extrapolation would discard the measured velocity. Keep the existing position-noise and acceleration-noise settings, `tracker.kf_r_pos` and `tracker.kf_q_a`.

Convert each predicted center and size at the boundary where a top-left rectangle is needed. A center of (320, 240) and a size of (80, 40) produce a top-left of (280, 220). The old code passed center coordinates as the top-left for search and jump checks. Correcting that offset affects these decisions independently of removing rotation compensation. Keep the internal box in delivered-image pixels, with caller-specific clipping at the image boundary.

### 2. Compare before accepting a measurement

1. Predict at the frame's capture time from the last accepted state. Retain that box and its validity with the source metadata carried by the YOLO request.
2. Produce the current candidate. With DCF off, evaluate the center filter correction or divergence reset on temporary state. Divergence is the distance from the predicted center to the measured center. Apply the existing limit based on the average box side length. With DCF on, let the existing DCF/NanoTrack fusion produce the display candidate, including the existing NanoTrack fallback when DCF confidence drops. Use the fused center as the predictor's measurement without adding another display-smoothing step.
3. Run the existing position and size jump checks using the pre-update prediction and previous accepted display box. Commit position, velocity, and size only when the candidate passes. A rejected candidate cannot influence later predictions. For a missed measurement, retain the accepted motion state while tracking remains eligible and project it to the current frame time. Existing detection cadence, jump thresholds, states, and loss thresholds still govern the result.

Exposing the current center filter directly from `NanoDcfTracker` would let a rejected candidate alter the next comparison and would leave the DCF-enabled case without ongoing motion updates. Move the live center state to the tracking thread and remove the existing local instance. Temporary evaluation does not create a second persistent predictor.

### 3. Recover from the source frame and keep worker ownership simple

The tracking thread owns the motion estimate, accepted size, and frame cache. The YOLO worker retains its existing read-only source frame reference and receives copies of comparison boxes and timestamps. A delayed result uses its saved prediction even if the source image has since been evicted. Recovery still requires that image.

On successful re-anchor, seed temporary motion state from the YOLO source box and replay successful catch-up measurements in capture order. Adopt the recovered state only when initialization succeeds. A local center divergence reset is not a YOLO re-anchor. An ordinary tracking miss retains the last motion estimate. Keep the existing opportunities to use a prior prediction as a reacquisition crop after loss and invalidate it at the existing failed-initialization boundary. Full reset or a new round clears the center and size together. This retains the existing search fallback without adding an out-of-order update path to the center filter. Failed initialization must not expose a partly recovered state or stale new-round output.

### 4. Publish one box on RK3576

Use the source frame timestamp for both the prediction and the box header. This removes the tracking node's orientation history and the pose-time mode. Keeping pose time solely to timestamp boxes would retain a timing dependency on gimbal samples. Keep the existing strictly increasing frame-observation guard, floating-point box, clipping, and reliable depth-10 delivery. Use an explicit re-anchor event to preserve the one-shot `Detection2D.id` marker across invalid or suppressed observations.

Remove the LOS estimator and ROS endpoint. Keep the separate OFF control path. It produces a single invalid box after ordinary output admission closes and before the bag seals. Timestamp this control message at the later of node time and the last box timestamp plus one microsecond. It uses no predictor state and must work while inference is still running.

HDMI continues to draw the accepted display box on its associated frame. The ROS debug image can retain its separate predicted outline for the same frame time. Keep the HDMI telemetry adapter and its `/mavros/imu/data` subscription. Camera calibration resolution and startup validation remain available to the camera and metadata contracts. The center predictor needs pixel coordinates and time.

### 5. Record the exact box through the direct admission path

Offer the same immutable `Detection2D` to the active round's recorder and publisher. Reuse the recorder's single-message admission and writer accounting. A subscription to the tracker’s own box topic would introduce transport delay and could miss the final OFF box. Use one queue slot for each box and keep `bag.observations.max_hz` as the box sampling limit. The final OFF box uses reserved control capacity and bypasses that rate limit. Keep raw IMU subscriptions, timestamps, topic remapping rules, per-topic losses, session boundaries, and storage limits. The asynchronous writer owns retained message payloads until written or dropped.

## Risks / Trade-offs

- **Rapid camera turns.** The predictor can follow measured pixel motion, but cannot compensate a new rotation during a dropout. Compare crop hits, rejected jumps, full-image fallback, and recovery time with the baseline on representative RK3576 recordings.
- **Accepted width and height may be noisy.** Dimensions are held across missed frames and updated with each accepted measurement. Include changing-size and near-edge targets in replay. Check size-sensitive decisions separately from the coordinate correction.
- **Different observation protocols can distort comparisons.** Report the legacy pair and the new standalone box as different protocols. Compare common box metrics using matched capture times, fixtures, and models. Keep historical diagnostic field identifiers and their decoding. Mark absent fields as unavailable.

## Migration Plan

1. Remove pose-time, LOS, and obsolete size/history tuning keys from shipped RK3576 camera, video, launch overrides, and replay templates wherever they occur. Preserve the initial-position and acceleration tuning keys. Document how to remove `publish_prediction`, `los.rate_filter_tau`, and `bag.topics.target_los.*` from local profiles. Report a supplied `publish_prediction=true` with capture-time migration guidance.
2. Check downstream deployment consumers for `/fpv/target_los` before rollout. Publish and record `/fpv/target_bbox` under its existing topic name and type. Keep existing bags readable and retain their former observation protocol identity.
3. Validate camera and video entry points on RK3576. Verify the two DCF modes, recorder readback, and continuous HDMI ON/OFF transitions with the selected board. Use the existing deployment backup and rollback process for the previous binary and matching configuration.
