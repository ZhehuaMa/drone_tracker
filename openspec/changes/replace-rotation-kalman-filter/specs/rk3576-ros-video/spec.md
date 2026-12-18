# Spec Delta

## MODIFIED Requirements

### Requirement: 时间与取最新帧保持一致

One consumer SHALL take the newest queued frame with its original gray pixels and playback-clock timestamp derived from video presentation time. The node SHALL permit frame skips without rewriting timestamps. A wait timeout SHALL either continue waiting or honor stop without reporting end of file. Box and debug image SHALL use the retained frame time. Actual publication time SHALL be recorded separately.

#### Scenario: 慢处理

- **WHEN** the source produces a frame every 33 ms and processing a frame takes 60 ms
- **THEN** the node can skip queued frames and retains each chosen frame's original time

#### Scenario: 等待中停止

- **WHEN** OFF arrives while a source waits ten seconds before its next frame
- **THEN** the node initiates cleanup without waiting for the full interval and completes in-flight resource access safely

#### Scenario: 默认观测不使用处理时间

- **WHEN** a frame is captured at 10.000 s and processing starts at 10.050 s
- **THEN** the target box is stamped 10.000 s and the publication call time can be inspected separately

### Requirement: ROS 接口和结果有效性保持兼容

The node SHALL retain its trigger, box, image, state, and recording interfaces under `target-observations` and the session catalog. Only consumed current-round frames SHALL publish frame results. Debug images SHALL remain independent of box suppression. Each round SHALL publish its first state and later changes. EOF and OFF MUST NOT become algorithmic target loss. The standalone OFF box SHALL use the control path.

#### Scenario: 无目标消息

- **WHEN** the tracker consumes a frame without a valid box
- **THEN** it publishes the box message with an empty `frame_id` and the capture timestamp

#### Scenario: 图像与预测时间不同

- **WHEN** a frame captured at T is processed after T and debug images are enabled
- **THEN** both message headers use T and the debug image is a BGR8 copy drawn without modifying shared pixels

#### Scenario: 状态重启

- **WHEN** two successive rounds begin in Detecting
- **THEN** each round may publish state 0 once and repeated state 0 within a round is suppressed
- **AND** state values remain `Detecting=0`, `TargetFound=1`, `Tracking=2`, and `TargetLost=3`

#### Scenario: 文件不会提前预览

- **WHEN** the video node initializes with `visualized_result=true` but has not received ON
- **THEN** it produces no playback, ROS debug image, or box

### Requirement: ROS bag 记录与关闭互斥

With `need_save=true`, the application SHALL record active-round messages using the fixed catalog in `rk3576-session-topic-recording`. It SHALL retain the specified raw inputs and offer the exact standalone target box constructed for publication. Retained inputs SHALL preserve the resolved name, original payload, and valid source timestamp. Published debug images SHALL be eligible for recording under the image policy. A bag with no admitted image MUST NOT contain image topic metadata. Recording MUST NOT activate debug-image publication. Video-file input SHALL NOT create independent camera-video recordings.

Disk writing SHALL remain separate from callbacks and tracking. The recorder SHALL enforce 256 message slots and 64 MiB including in-flight work. A box SHALL consume one slot and its accounted payload. Overflow SHALL be counted and mark the session incomplete. Admission MUST NOT wait for storage. Intentional sampling and unexpected losses SHALL remain separately visible.

OFF, EOF, round-ending failures, and normal exit SHALL close the current session. The authoritative OFF and final invalid box SHALL be offered before sealing. Late callbacks MUST NOT access a destroyed writer or submit old work to a new session. Bag failures SHALL report the original reason and admission and write counts. They MUST NOT stop healthy tracking, HDMI, or independent camera video. Existing directories MUST NOT be overwritten. Successful policy-complete closure SHALL be distinguishable from incomplete, failed, and storage-limited results.

#### Scenario: EOF 与姿态回调并发
- **WHEN** image processing reaches EOF while an attitude callback is submitting recording work
- **THEN** the message is either accepted into the old session before sealing or rejected safely, without accessing a released writer or entering a later session

#### Scenario: 目录不可写或已存在
- **WHEN** ON needs a bag in an unwritable directory or would collide with existing evidence
- **THEN** the session reports an open failure, existing evidence is retained, and a healthy tracking round can still run

#### Scenario: bag 写入失败
- **WHEN** disk writing fails during a round with tracking and independent camera recording enabled
- **THEN** the bag reports the original failure, accepted, written, and unwritten counts; healthy tracking, HDMI, and camera recording continue

#### Scenario: 队列达到容量
- **WHEN** disk writing lags and retained recording work reaches a message or byte limit
- **THEN** submission does not wait for disk progress, unexpected drops are counted, and the session is marked incomplete while tracking and display continue

#### Scenario: 禁用调试图像
- **WHEN** `need_save=true` and `visualized_result=false` for an ON/OFF round that produces target observations
- **THEN** the readable closed bag includes retained observations and other received catalog topics, but contains no tracker_image messages or metadata

#### Scenario: bag 完整性回查
- **WHEN** a session closes after OFF or EOF without detected unexpected losses or write errors
- **THEN** a reader can reach the end of every split file, its message counts equal successful writes, retained timestamps and recognizable payloads match their inputs, and intentional sampling is explicitly reported

#### Scenario: 开启图像也不写入 bag
- **WHEN** `need_save=true`, `visualized_result=true`, and ON processing publishes images and receives body IMU
- **THEN** the bag can contain policy-selected original images and retained IMU and target box messages. Recording preserves the publication behavior and capture timestamp

#### Scenario: 仅余一个消息位置
- **WHEN** a target box fits in the byte budget and the applicable admission class has one message slot
- **THEN** the box can enter that slot and the queue remains within its limits

#### Scenario: 无记录请求
- **WHEN** `need_save=false`, body IMU arrives, and target observations are produced
- **THEN** observations retain their normal behavior, no bag is created, and `recording.enabled` independently controls original-camera video recording
