# Spec Delta

## MODIFIED Requirements

### Requirement: 视频内参与启动配置显式提供

RK3576 ROS video input SHALL resolve camera geometry according to `camera-intrinsics`. Intrinsics are camera geometry values used to convert image pixels into directions for rotation compensation and prediction. Each valid explicit `camera.fx/fy` SHALL be used directly in decoded-image pixels without scaling by requested camera output or HDMI size. Each omitted focal axis SHALL be calculated from explicitly supplied physical inputs for the camera that recorded the video. Both focal values SHALL be finite and positive. The center SHALL always be `(decoded_width / 2.0, decoded_height / 2.0)`. Legacy ROS `camera.cx/cy` inputs SHALL be rejected with removal guidance. Jetson SHALL use the same focal and center resolution rules while retaining its explicit physical-camera configuration support.

`rk3576_video.launch.py` SHALL accept `params_file` and explicit `video_source`. Launch SHALL override only the specified video path without implicitly changing algorithm parameters. RK3576 startup configuration SHALL remain fixed for the node lifetime. Runtime changes to models, inputs, intrinsics, algorithms, recording options, or clock configuration SHALL fail explicitly instead of returning success while retaining old values.

#### Scenario: 原尺寸内参
- **WHEN** decoded video is 640 by 480 and focal overrides are `fx=800`, `fy=810` with no center inputs
- **THEN** tracking uses those unchanged focal values and calculated center `(320,240)` without using `mv_camera.output_width_px`

#### Scenario: 漏填或非法值
- **WHEN** a focal override is zero or nonfinite, or an omitted focal axis lacks explicit physical recording-camera inputs
- **THEN** initialization reports the specific invalid or missing parameter

#### Scenario: 禁止运行期时钟切换
- **WHEN** an initialized node receives `use_sim_time=true`
- **THEN** the update fails and explains that this entry point requires a fixed real-time system clock

#### Scenario: Physical recording-camera configuration
- **WHEN** a video decoded at 960 by 600 omits focal overrides and explicitly supplies a 4 mm recording lens, 3 micrometer pixels, and reference dimensions 1920 by 1200
- **THEN** both focal values are approximately `666.6666666666666` and center is `(480,300)`
