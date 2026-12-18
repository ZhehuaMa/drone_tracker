# Spec Delta

## ADDED Requirements

### Requirement: RK3576 publishes a standalone capture-time box

RK3576 SHALL publish `vision_msgs/msg/Detection2D` on `/fpv/target_bbox`. Each frame observation SHALL use the frame capture timestamp. Box calculation and publication SHALL operate without camera orientation. RK3576 SHALL NOT calculate or publish target line of sight.

#### Scenario: Frame, pose, and processing times differ

- **WHEN** an accepted frame was captured at 10.000 s, the latest gimbal message is stamped 10.030 s, and processing begins at 10.050 s
- **THEN** the box describes 10.000 s, its header uses 10.000 s, and no `/fpv/target_los` message is sent

#### Scenario: There is no gimbal publisher

- **WHEN** an accepted frame has a valid box and no gimbal messages have arrived
- **THEN** the box is published normally

### Requirement: Round time guards suppress repeated and backward frame observations

Within a round, frame observation timestamps SHALL increase strictly. Repeated or backward observations SHALL be suppressed with a diagnostic reason. Box suppression SHALL NOT itself suppress a debug image or a state change. A new round SHALL clear the publication time guard.

#### Scenario: Repeated timestamp

- **WHEN** two otherwise publishable observations have an equal frame timestamp within a round
- **THEN** only the first box is published and suppression of the second is reported

#### Scenario: Clock restarts between rounds

- **WHEN** one round ends at 100 s and an established new round starts with a frame at 50 s after old work completes
- **THEN** the new round can publish the box at 50 s

### Requirement: Retired pose-time configuration has migration guidance

RK3576 SHALL use capture-time box publication with the packaged camera and video profiles. A startup override requesting the retired `publish_prediction=true` behavior SHALL be rejected with instructions to remove that override.

#### Scenario: A deployment still requests pose time

- **WHEN** an operator starts the updated node with `publish_prediction=true`
- **THEN** startup reports that pose-time publication has been removed and explains that boxes use capture time

## MODIFIED Requirements

### Requirement: 框的浮点精度和有效性明确

The published box SHALL preserve the floating-point predicted center and size after clipping to the delivered image. A box SHALL use `frame_id = "camera_frame"` only when tracking is valid, all box components are finite, and the clipped box has positive area. An invalid box SHALL use an empty `frame_id`. The integer display box MUST NOT replace the floating-point observation.

#### Scenario: 小数中心保留

- **WHEN** a valid predicted box has center (768.5, 480.25) and size (20.5, 30.25) inside the delivered image
- **THEN** the message preserves those values without integer truncation

#### Scenario: 预测完全越界

- **WHEN** the tracker is active and the predicted box has no positive-area intersection with the image
- **THEN** the observation has an empty `frame_id`

#### Scenario: 有框但无相机姿态

- **WHEN** a valid box is available and the tracker has received no camera orientation
- **THEN** the observation uses `camera_frame`

#### Scenario: HDMI resolution differs from input resolution

- **WHEN** the delivered image is 1920 by 1200 and the HDMI output is 720 by 480
- **THEN** the published box uses 1920 by 1200 image coordinates and clipping bounds

### Requirement: Duplicate suppression preserves the next re-anchor marker

A successful re-anchor at a timestamp that cannot be published SHALL leave the re-anchor marker pending. The next valid box with a publishable timestamp SHALL use `id = "reanchored"`. A new round SHALL clear any pending marker.

#### Scenario: Re-anchor lands on a repeated observation time

- **WHEN** a successful re-anchor has the same timestamp as the last published box
- **THEN** that box is suppressed and the next valid box at a newer time carries the marker

### Requirement: OFF 发送一次明确的失效观测

OFF SHALL close normal output for an established round and attempt one invalid control box. Use empty `frame_id` and `id` and the later of node time and the last box time plus one microsecond. Offer it before bag sealing. The notification SHALL count separately from frame results. HDMI MUST NOT wait for inference or storage.

#### Scenario: 推理阻塞时 OFF

- **WHEN** OFF ends an established round with inference still in progress
- **THEN** the invalid box is offered before bag sealing, the HDMI target outline clears, and the completed old inference cannot publish a valid box

#### Scenario: 重复停止

- **WHEN** the same established round receives two OFF events and HDMI preview continues
- **THEN** only one invalid box is attempted and no ROS preview image is generated
- **AND** OFF before any ON creates no notification, and the notification does not count as algorithmic target loss

### Requirement: ROS 消息队列和可靠性按观测用途配置

Delivery settings specify reliability and queue size. The box publisher SHALL use reliable delivery with depth 10. `/fpv/tracker_image` SHALL use best effort with depth 1. The recorder SHALL use best effort with depth 10 for `/fpv/gimbal` and depth 100 for `/mavros/imu/data`. The HDMI telemetry subscription SHALL retain its own vehicle IMU handling. Remaining business endpoints SHALL retain their delivery settings. Preview MUST NOT initiate ROS image publication.

#### Scenario: 兼容图像订阅

- **WHEN** `visualized_result=true` and the round consumes a frame
- **THEN** a compatible best-effort subscriber can receive the debug image, and frames outside the active round remain HDMI preview only

#### Scenario: MAVROS 姿态不替代云台

- **WHEN** `/mavros/imu/data` arrives with no gimbal sample
- **THEN** enabled recording can retain the raw message, HDMI can use its vehicle orientation, and the box path is independent of both IMU sources

## REMOVED Requirements

### Requirement: 目标框与视线消息具有共同身份

**Reason**: RK3576 publishes one box observation.
**Migration**: Subscribe to `/fpv/target_bbox` without waiting for a paired message.

### Requirement: 角速度补偿相机旋转并按时间平滑

**Reason**: The line-of-sight estimator is removed.
**Migration**: Remove the `/fpv/target_los` dependency and `los.rate_filter_tau` override.

### Requirement: 参考时刻与相机姿态一致

**Reason**: All frame observations describe capture time.
**Migration**: Remove the `publish_prediction` override and use the box header timestamp.

### Requirement: 重复抑制与速度复位各自生效

**Reason**: Frame time guards and box re-anchor behavior have standalone requirements.
**Migration**: Use the box suppression evidence and the one-shot `reanchored` marker.

### Requirement: The re-anchor marker does not alter LOS publication

**Reason**: Line-of-sight publication is retired.
**Migration**: Read the re-anchor marker on `/fpv/target_bbox`.

### Requirement: 姿态重复和回退不制造倒序观测

**Reason**: Box timing no longer depends on pose history.
**Migration**: Use the frame observation time guard and begin a new round after a clock rollback.

### Requirement: 观测启动配置与实际像素一致

**Reason**: Delivered-image clipping remains part of the box contract and calibration remains a separate startup contract.
**Migration**: Remove the retired observation parameters from local profiles and retain camera calibration settings required by the camera profile.
