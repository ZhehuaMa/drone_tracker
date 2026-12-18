# Spec Delta

## MODIFIED Requirements

### Requirement: 图像与预测消息保持原有语义

The camera SHALL retain its trigger, state, and debug-image interfaces and follow `target-observations` and the bag catalog for boxes and recording inputs. One consumer SHALL select the newest frame with its pixels and source time intact. Only consumed current-round frames SHALL produce frame results. `visualized_result` controls debug output independently of box validity and suppression. OFF follows the standalone box control contract.

#### Scenario: 帧时间与当前时间不同

- **WHEN** a retained frame was captured at T, processing occurs 20 ms later, and debug images are enabled
- **THEN** the box and independent BGR8 debug image both use T, regardless of gimbal message timing
- **AND** drawing leaves shared grayscale pixels intact, and T is labeled as exposure time only when supported by evidence

#### Scenario: 无目标新轮

- **WHEN** two rounds begin in Detecting and consume a frame with no valid target
- **THEN** each round can publish state 0 and an invalid box with empty `frame_id`
- **AND** states publish on the first value or changes using `Detecting=0`, `TargetFound=1`, `Tracking=2`, and `TargetLost=3`
- **AND** OFF or device failure does not produce a TargetLost state

#### Scenario: 预览不扩展 ROS 图像

- **WHEN** continuous preview is enabled along with `visualized_result=true` and frames arrive before ON and after OFF
- **THEN** HDMI updates while no preview debug images, boxes, or states are published
- **AND** the one invalid OFF box remains eligible as a control notification
- **AND** late old-round frames cannot start publication, while messages already handed to ROS retain normal delivery semantics

#### Scenario: 缺姿态不阻止独立显示

- **WHEN** the current round produces a valid box, no gimbal data is available, and HDMI and debug images are enabled
- **THEN** the frame can produce a valid ROS box, a same-frame HDMI target outline, and an independent debug image
- **AND** the HDMI vehicle IMU input remains active, and the bag can retain the debug image under its sampling policy
