# Spec Delta

## MODIFIED Requirements

### Requirement: 相机入口和配置显式且固定

The production node SHALL accept camera shorthand consisting of `video` followed by one or more decimal digits, and absolute `/dev` paths. It SHALL verify actual device capabilities. `rk3576_camera.launch.py` SHALL accept `params_file` and explicit `video_source`, and override only the input path. Camera configuration SHALL identify the sensor model, media device, sensor entity, dimensions, device frame rate, and `capture_mode`. `mv_camera.sensor_model` SHALL accept `ar0234` or `sc233hgs`, with `ar0234` as the default when omitted. Capture mode SHALL be `continuous` or `software_trigger`. Software triggering SHALL require a finite `trigger_rate_hz` between 1 and device fps; continuous mode SHALL require zero. SC233HGS software triggering SHALL fail during initialization with a clear unsupported-mode error. Camera fields SHALL use the `mv_camera` prefix and retain `sensor_model`, `media_device`, `sensor_entity`, and `buffer_count` names.

Camera input SHALL require `use_history_timestamp=false` and `use_sim_time=false`. `need_save` SHALL control only ROS message recording and MUST NOT cause camera initialization to fail merely because it is true. Model paths SHALL retain the existing four-file role rules. Camera geometry SHALL follow `camera-intrinsics`: each omitted `camera.fx/fy` SHALL be derived from physical inputs, valid explicit focal overrides SHALL remain in delivered-image pixels, and the center SHALL be calculated from the delivered resolution. An intrinsic is a camera geometry value used to convert image pixels into camera directions. The node SHALL reject legacy ROS `camera.cx/cy` inputs with migration guidance. Runtime changes to input, mode, rates, intrinsics, models, algorithms, clocks, recording, or sensor model SHALL fail explicitly.

Original-camera recording SHALL use independent `recording.*` startup parameters and follow `rk3576-camera-recording`. Only SC233HGS camera input SHALL actually enable the recording requested by `recording.enabled=true`. An AR0234 or video input requesting it SHALL complete node initialization and explicitly report unsupported recording after ON. Invalid SC233HGS recording-only configuration SHALL complete node initialization and report recording failure for that round after ON. Runtime `recording.*` changes SHALL fail. Disabled recording SHALL preserve capture configuration and mode without creating recording processes or video files. Continuous preview means RK3576 production camera input with `osd.enabled=true`; it SHALL capture and display after successful initialization while tracking and recording wait for ON. With `osd.enabled=false`, capture SHALL retain the original ON/OFF lifecycle. Original-camera recording MUST NOT implicitly enable a ROS bag, which is a recording of ROS messages.

#### Scenario: 合法软件模式
- **WHEN** AR0234 uses 1920 by 1200 input, device fps 60, software triggering at 20 Hz, valid models, and resolvable intrinsics
- **THEN** with `osd.enabled=false`, initialization waits for ON without capturing and does not treat trigger rate as device fps

#### Scenario: 多位设备号
- **WHEN** `video_source=video10` or `/dev/video10` satisfies the other camera requirements
- **THEN** the node treats it as a camera device rather than a video file

#### Scenario: 标定前使用模拟内参
- **WHEN** 1920 by 1200 input supplies user-confirmed simulated `fx=fy=1000.0` and omits center inputs
- **THEN** integration testing is permitted with calculated center `(960,600)`, and evidence identifies the simulated source without claiming measured calibration or rotation accuracy
- **THEN** applying measured focal calibration requires replacing the overrides and restarting

#### Scenario: 记录请求
- **WHEN** camera input requests `need_save=true`
- **THEN** initialization succeeds and ON attempts ROS bag recording; continuous preview can display earlier and this request does not enable original-camera recording

#### Scenario: 运行期改频率
- **WHEN** an initialized node receives an update to `mv_camera.trigger_rate_hz`
- **THEN** it rejects the update and explains that restart is required

#### Scenario: 合法 SC233HGS 连续配置
- **WHEN** SC233HGS uses continuous capture, zero trigger rate, valid models, and resolvable intrinsics
- **THEN** tracking waits for ON; OSD-enabled preview starts automatically, other capture waits for ON, and no trigger command is sent or trigger-specific configuration required

#### Scenario: SC233HGS 配置软件触发被拒绝
- **WHEN** SC233HGS requests software triggering
- **THEN** initialization reports that the sensor does not support that mode without starting capture or silently switching to continuous mode

#### Scenario: 运行期改传感器型号
- **WHEN** an initialized node receives an update to `mv_camera.sensor_model`
- **THEN** it rejects the update and explains that restart is required

#### Scenario: 独立录像配置
- **WHEN** SC233HGS requests `need_save=true` and valid `recording.enabled=true`
- **THEN** initialization succeeds, continuous preview may display, and ON independently attempts the ROS bag and original-camera video sessions regardless of debug-image or OSD switches

#### Scenario: 运行中修改录像周期
- **WHEN** a running node receives a change to `recording.sync_interval_ms`
- **THEN** it rejects the change and explains that restart is required

#### Scenario: 其他输入启用新录像
- **WHEN** AR0234 or video input requests `recording.enabled=true`
- **THEN** initialization succeeds and ON explicitly reports independent video recording unavailable while `need_save` retains control of ROS bag recording

#### Scenario: Jetson 输入行为保留
- **WHEN** Jetson input requests `recording.enabled=true`
- **THEN** the existing Jetson rule rejects that configuration independently of the RK3576 recording split

#### Scenario: AR0234 持续预览
- **WHEN** valid AR0234 software capture has `osd.enabled=true` before ON
- **THEN** service startup captures at the configured period and displays preview without invoking tracking; OFF does not stop periodic sensor capture

#### Scenario: Physical focal values replace static examples
- **WHEN** native 1920 by 1200 camera input uses a 4 mm lens, 3 micrometer pixels, and omits focal overrides and center inputs
- **THEN** initialization resolves `fx=fy` near `1333.3333333333333` and center `(960,600)`
