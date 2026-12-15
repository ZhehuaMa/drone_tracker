# RK3576 Offline execution

[Documentation index](../README.md) · [Evaluation](../testing/offline-evaluation.md)

Offline runs the production detection and tracking pipeline on a complete video
cache and selected recorded ROS inputs. It uses the normal ROS parameter file.
Models, camera geometry, tracking thresholds, `publish_prediction`,
`los.rate_filter_tau`, and `visualized_result` keep their usual meanings.

## Configuration and execution

Extend a valid RK3576 parameter file with:

```yaml
drone_tracker_node:
  ros__parameters:
    execution.mode: Offline
    diagnostics.mode: basic
    use_sim_time: false
    use_history_timestamp: false
    offline.video: recordings/clip.mp4
    offline.bags: [recordings/sensors]
    offline.input_topics: [/fpv/gimbal, /mavros/imu/data]
    offline.required_topics: [/fpv/gimbal]
    offline.source_origin_ns: 1700000000000000000
    offline.video_time_offset_ns: 0
    offline.control_source: automatic
    offline.output_directory: runs/clip-001
    offline.preparation_timeout_s: 300.0
    offline.cleanup_timeout_s: 30.0
```

This extension is not a complete model/camera configuration. Keep the four
`tracker.*` model paths from your existing shared configuration. Replacing
`tracker.yolo_engine` selects another compatible detector; no regression request
or model bundle is involved. Relative model paths retain the installed `models/`
resolution. Offline input/output paths resolve relative to the shared file.

```bash
ros2 run drone_tracker drone_tracker_node --ros-args --params-file offline.yaml
rk3576_offline_evaluate runs/clip-001 --output evaluations/clip-001
```

Replay follows the production node's resolved topic names. For example, a remap
targeted at `drone_tracker_node`, such as
`-r drone_tracker_node:/fpv/gimbal:=/recorded/gimbal`, applies to both the production
subscription and its recorded-input publisher. Keep `offline.input_topics` set to
the original bag topic `/fpv/gimbal`.

Omitting `execution.mode` preserves Online. Dormant Offline paths are not opened
in Online. Unknown Offline keys, duplicate mappings, invalid types, incompatible
clock options, overlapping paths, and existing output destinations fail startup.
Set `diagnostics.mode` to `basic` or `detail`; `off` is rejected for Offline.
The runner starts its own diagnostic worker and isolated localhost ROS domain.
Physical capture, display, and original-camera encoding settings are recorded as
inactive. Image publication still follows `visualized_result`.

## Preparation and clock alignment

The installed FFmpeg decoder accepts supported eight-bit MJPEG, H.264, and FFV1
luminance formats. Every decoded frame must retain its original size, pixels,
presentation timestamp, and verified ending interval. Missing/repeated/decreasing
times, changing dimensions, unsupported formats, source mutation, or allocation
failure prevent all timed supply. There is no truncation or streaming fallback.

The complete cache uses at least `frame_count * width * height` bytes. For example,
1,200 Gray8 frames at 1920 by 1200 require 2,764,800,000 pixel bytes, plus models,
queues, ROS, diagnostics, and other process storage. Preparation records duration,
cache bytes, resident/peak process memory, and available-memory observations.

Set `offline.source_origin_ns` to the original recording time S0 that corresponds
to playback zero. Set `offline.video_time_offset_ns` to the video's presentation
zero relative to S0. These values require real recording evidence. The runner does
not infer alignment from filenames or nominal frame rate. SQLite3 bag directories,
including split bags described by metadata, and individual SQLite3 files are
accepted. Supported payloads are `sensor_msgs/msg/Imu`, `nav_msgs/msg/Odometry`,
and selected `std_msgs/msg/Header` tracker controls.

For an IMU at S0 + 95 ms and a video frame at S0 + 100 ms, replay retains their
5 ms separation. At paired system origin E0 and monotonic origin M0:

1. Original offset is `r = original_time - S0`.
2. Replayed header time is `E0 + r`.
3. Planned supply time is `M0 + r`.

The frame interface floors nanoseconds to microseconds. The runner verifies the
entire rebased schedule before release and rejects any resulting collision.
Message adapters rewrite only `header.stamp` (`stamp` for Header). Other fields,
including covariance, orientation and duration values, remain unchanged. Source
header time selects the schedule; bag indexing time is retained separately.
Required gimbal readiness uses an actual sample at or before S0 and acknowledgment
from the production callback. It never seeds a future pose or synthetic attitude.

## Playback and controls

One independent supplier advances through the original schedule even if tracking
takes 388 ms. Late inputs retain their original deadlines. Messages precede frames
at equal planned times, with stable declared-bag ordering. The default queue holds
32 frame references. A full queue rejects the arriving frame; the consumer can
discard accepted older frames to select the latest. These are separate outcomes.

`control_source: automatic` sends ON through the normal trigger topic after input
readiness. `recorded` requires selecting `/fpv/tracker_trigger` and provides the
sole ON/OFF authority. OFF closes that round's gate; a later ON continues at the
current clip position. It does not rewind the recording or carry old model state.
Conflicting live input/output publishers fail the isolated execution.
SIGINT also cancels preparation of the video cache and selected messages. Handled
interruption returns 130 and preserves incomplete evidence, including when a
finite preparation or cleanup budget expires after cancellation.

## Evidence and completion

Each new run contains `configuration.yaml`, `configuration.resolved.json`,
`run.json`, `preparation.json`, `frames.jsonl`, `replay.jsonl`,
`frame-dispositions.json`, `publications.jsonl`, `outputs/`, `diagnostics/`,
and `completion.json`. The [component ownership guide](../../src/offline/README.md)
describes their clocks, writers, and release conditions. All file hashes are
sealed into completion after writers close. Original inputs and existing runs
remain unchanged.

All produced bbox, LOS (camera-to-target direction), tracking-state, status-text,
and enabled tracking-image messages are retained without intentional sampling.
This policy is independent of Online `need_save`, `bag.*` rates, and image limits.
`offline.output_queue_bytes` bounds retained payloads, including in-flight writes.
Publication callers never wait for disk progress. Queue loss, disk/open/close
failure, diagnostic loss, or readback mismatch makes the run incomplete.

A successful publication call, captured attempted payload, actual subscriber
delivery, and successful storage are four distinct facts. The publication index
retains independent bbox/LOS starts, completions, success/failure, identities, and
bag-item links. Capturing a payload does not prove subscriber receipt. Recording
adds workload overhead and is part of this Offline execution.

End of file (EOF) stops supply after the verified final interval and lets accepted tail work
finish. No dummy frame consumes a late detector result. Cancellation and partial
initialization stop only owned resources and retain incomplete evidence. Finite
preparation/cleanup budgets protect hung startup or shutdown without freeing
possibly active device resources.

| Exit | Meaning |
|---:|---|
| 0 | Complete EOF and closed mandatory evidence |
| 1 | Ordinary failure, timeout, or incomplete evidence |
| 2 | Invalid configuration |
| 130 | Handled interruption |

Forced termination has no fabricated successful completion. A missing completion
record always means incomplete evidence.
