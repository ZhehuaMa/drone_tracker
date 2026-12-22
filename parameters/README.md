# RK3576 configuration

[Project overview](../README.md) · [Documentation index](../docs/README.md)

This directory contains ROS parameter templates. Copy a template into your own configuration before filling model paths, input-image calibration, and the actual camera topology.

`execution.mode` defaults to `Online`. Set it to `Offline` in the same parameter
file to run recorded inputs. Shared `tracker.*` model paths, camera geometry,
and `visualized_result` remain authoritative.
Set `diagnostics.mode` to `basic` or `detail` and provide the `offline.*` fields
shown in the [Offline guide](../docs/operations/RK3576_OFFLINE.md). Relative Offline
paths use the parameter file's directory. Dormant Offline paths are ignored in
Online. Mandatory unsampled Offline output capture is independent of `need_save`
and `bag.*` sampling. Hardware capture/display/encoding settings are inactive.

In Online and Offline mode, `tracker.yolo_interval` counts processed tracker
updates. Its default of 4 makes updates 4, 8 and 12 eligible during tracking.
Explicit settings such as 2 or the balloon template's 3 override that default.
Acquisition offers every update. Each search uses the region of interest
(ROI) around the expected target, or the full image if no region is available.
A completed ROI miss reserves one full-image search on the newest waiting
frame or the next eligible newer input. For example, a miss on 100 can add
101 while keeping 104 due. Preparation and execution errors do not reserve
another search. With a loss limit of 5, tracking times out after 61 updates
without a result at interval 4, or 31 at interval 2.

RK3576 templates include the complete startup `bag.*` profile. `need_save` controls
ON/OFF message sessions; `recording.*` independently controls original-camera
video. `bag.topics.<id>.name` selects a fixed typed input. Zero `max_hz` retains
every received message. A 200 Hz IMU limited to 100 Hz selects samples at least
10 ms apart; reception and decoding still consume resources. Sampling uses
elapsed monotonic time, while bag indexing preserves valid source time and uses
captured system-clock receipt time only for headerless messages or diagnosed
invalid stamps. Use `bag.observations.max_hz` for ordinary target boxes. All recording
settings require restart. See the [session recording guide](../docs/operations/RK3576_SESSION_RECORDING.md)
for the catalog, protected events, image byte limits, queue limits and storage policy.

Enabled SC233HGS recording defaults to `recording.codec: mjpeg` (hardware JPEG in MOV).
Set `recording.jpeg_quality` from 1 to 100, default 90. To retain H.264 in MPEG-TS,
set `recording.codec: h264` and restart the service. A bitrate alone does not select H.264.
`recording.bitrate_bps` sets the H.264 target in bits per second.
The default is `90000000` (90 Mbps). An explicit startup value takes precedence.
See the [camera recording guide](../src/platform/rk3576/recording/README.md#build-and-enable) for storage estimates.

| Template | Input and defaults |
|---|---|
| [rk3576_video_params.yaml](rk3576_video_params.yaml) | Local MJPEG video; model paths and calibration must be supplied |
| [rk3576_ar0234_camera_params.yaml](rk3576_ar0234_camera_params.yaml) | AR0234 camera; software triggering by default; model paths must be supplied |
| [rk3576_sc233hgs_production_params.yaml](rk3576_sc233hgs_production_params.yaml) | SC233HGS continuous capture; production paths and display/recording defaults require review for the actual board |

The camera templates derive focal values from the configured lens and pixel pitch. This approximation does not establish measured angular accuracy. Model, capture, clock, display, and recording settings are fixed at startup; restart the node after changing them. The [platform guide](../src/platform/README.md#camera-sources-and-configuration) explains supported fields and constraints.

RK3576 target observations are always capture-time boxes. Remove retired
`publish_prediction`, `los.rate_filter_tau`, and `bag.topics.target_los.*`
overrides from local profiles. RK3576 does not create `/fpv/target_los`. Both
platforms resolve intrinsics in delivered-image pixels, independent of HDMI
dimensions. See [platform observations](../src/platform/README.md#rk3576-standalone-target-observations)
for time, validity, QoS and bag behavior.

## Lens and image geometry

`mv_camera.focal_length_mm` is lens focal length in millimeters. `pixel_size_um`
is physical sensor pixel pitch in micrometers; the calculation assumes square
pixels. `width_px/height_px` describe the reference image at that pixel pitch.
For a resized video, retain the recording camera's reference dimensions and use
the decoded dimensions as the delivered size. Unknown cropping or binning needs
its own calibration; the node does not infer it.

Each omitted `camera.fx/fy` is calculated as:

```text
fx = focal_length_mm * 1000 / pixel_size_um * delivered_width / reference_width
fy = focal_length_mm * 1000 / pixel_size_um * delivered_height / reference_height
cx = delivered_width / 2.0
cy = delivered_height / 2.0
```

For example, a 4 mm lens and 3 micrometer pixels give `fx=fy=1333.333...` at
native resolution. Changing to an 8 mm lens doubles those values after restart.
A measured positive `camera.fx` or `camera.fy` independently overrides its axis
in delivered-image pixels and is never rescaled. Explicit zero, NaN, infinity,
or an invalid type is an error rather than a request for calculation.

The ROS video template deliberately has invalid physical placeholders. Fill its
lens, pixel pitch, and reference dimensions for the camera that recorded the
video, or uncomment both focal overrides. Video derivation requires those four
physical fields explicitly; it never borrows unrelated default camera geometry.

Remove `camera.cx/cy` from old ROS files: both platforms always calculate the
center from delivered resolution. Lens, geometry, and focal changes require a
node restart. For rollback, restore the previous binary together with its
previous RK3576 configuration. The standalone `replay_fp16.yaml` and
`replay_int8.yaml` files keep an empty `camera` map for configuration
compatibility. Their tracking prediction uses pixel motion and frame times only;
remove old `fx/fy/cx/cy` overrides from local replay files.
