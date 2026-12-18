# Spec Delta

## ADDED Requirements

### Requirement: Record the standalone box offered for publication

The recorder SHALL accept the exact target box offered to the ROS publisher for the active round. The box SHALL consume one message slot. Its valid header timestamp SHALL be the bag timestamp. The session SHALL contain no `/fpv/target_los` entry. Raw gimbal and vehicle IMU messages SHALL keep their existing catalog policies.

#### Scenario: Frame and two raw IMU samples

- **WHEN** one box is offered at 10.000 s and the active session receives both eligible raw IMU messages
- **THEN** readback shows the exact box at 10.000 s and both original IMU payloads at their respective timestamps

#### Scenario: One ordinary slot remains

- **WHEN** a target box fits the byte budget and there is one available ordinary message slot
- **THEN** admission can retain the box in that one slot

#### Scenario: Queue or byte limit is exhausted

- **WHEN** a target box cannot fit the applicable capacity
- **THEN** the recorder counts the drop and reports incomplete coverage without waiting for storage

### Requirement: Session admission remains bounded

Retained work SHALL stay within 256 message slots and 64 MiB, including in-flight work. Admission SHALL account for dynamic arrays and strings. Admission MUST NOT wait for disk progress.

#### Scenario: Large array and slow disk

- **WHEN** an image or variable-length motor message would exceed the byte limit while the writer is slow
- **THEN** admission immediately rejects the item and reports the recording gap

## MODIFIED Requirements

### Requirement: Fixed startup catalog covers the application interfaces

The RK3576 recorder SHALL use all entries in the application catalog for its default profile. It SHALL freeze resolved names, message types, timestamp rules, delivery settings, and sampling limits at startup. It MUST NOT add topics through runtime graph discovery. For subscription-backed entries, a publisher that starts later SHALL be able to connect to the configured subscription.

#### Scenario: Default application catalog and policies
- **WHEN** the default application profile is selected without name or rate overrides
- **THEN** recording uses the following complete catalog and its declared timestamp and rate defaults

This catalog defines the default application profile. Topic-name overrides select a different resolved name for the same entry and message type; they do not add dynamically discovered topics. `H` means `header.stamp`, `S` means the message's own `stamp`, and `R` means recorder receipt time. Receipt time is the ROS system-clock time captured at recording callback entry. Source timestamps describe the original measurement or event, rather than when the file was written.

| Stable entry ID | Default topic | Message type | Time | Default maximum Hz |
|---|---|---|---|---:|
| body_imu | `/mavros/imu/data` | `sensor_msgs/msg/Imu` | H | 100 |
| gimbal | `/fpv/gimbal` | `sensor_msgs/msg/Imu` | H | 100 |
| odom | `/fpv/odom` | `nav_msgs/msg/Odometry` | H | 50 |
| rc_in | `/mavros/rc/in` | `mavros_msgs/msg/RCIn` | H | 25 |
| flight_state | `/mavros/state` | `mavros_msgs/msg/State` | H | 0 |
| extended_state | `/mavros/extended_state` | `mavros_msgs/msg/ExtendedState` | H | 0 |
| battery | `/mavros/battery` | `sensor_msgs/msg/BatteryState` | H | 0 |
| pressure | `/fpv/static_pressure` | `sensor_msgs/msg/FluidPressure` | H | 25 |
| temperature | `/fpv/temperature_baro` | `sensor_msgs/msg/Temperature` | H | 25 |
| low_level_feedback | `/fpv/low_level_feedback` | `quadrotor_msgs/msg/LowLevelFeedback` | H | 0 |
| gimbal_mode | `/fpv/gimbal_mode` | `std_msgs/msg/String` | R | 0 |
| trigger | `/fpv/tracker_trigger` | `std_msgs/msg/Header` | S | 0 |
| altitude | `/fpv/altitude` | `std_msgs/msg/Float64` | R | 25 |
| gps_raw | `/mavros/gpsstatus/gpsraw` | `mavros_msgs/msg/GPSRAW` | H | 0 |
| gps_fix | `/mavros/global_position/global` | `sensor_msgs/msg/NavSatFix` | H | 0 |
| failsafe | `/fpv/failsafe` | `std_msgs/msg/Bool` | R | 0 |
| motor_rpm | `/fpv/motor_rpm` | `std_msgs/msg/Float32MultiArray` | R | 25 |
| control | `/fpv/control_command` | `quadrotor_msgs/msg/ControlCommand` | H | 0 |
| control_raw | `/fpv/control_command_raw` | `quadrotor_msgs/msg/ControlCommand` | H | 0 |
| arm | `/fpv/arm` | `std_msgs/msg/Bool` | R | 0 |
| offboard | `/fpv/offboard` | `std_msgs/msg/Bool` | R | 0 |
| tracker_state | `/fpv/tracker_state` | `std_msgs/msg/Int8` | R | 0 |
| radar_state | `/fpv/radar_state` | `std_msgs/msg/Int8` | R | 0 |
| mission_state | `/fpv/mission_state` | `std_msgs/msg/Bool` | R | 0 |
| mission_start | `/fpv/mission_start` | `std_msgs/msg/Bool` | R | 0 |
| target_bbox | `/fpv/target_bbox` | `vision_msgs/msg/Detection2D` | H | 0 |
| tracker_image | `/fpv/tracker_image` | `sensor_msgs/msg/Image` | H | 2 |
| status_text | `/mavros/statustext/send` | `mavros_msgs/msg/StatusText` | H | 0 |
| radar_target | `/fpv/radar/target` | `nav_msgs/msg/Odometry` | H | 0 |
| radar_interceptor | `/fpv/radar/interceptor` | `nav_msgs/msg/Odometry` | H | 0 |

Zero maximum Hz means no frequency sampling. Radar and externally supplied command topics remain catalog entries when their publishers are absent. The optional bench profile adds `bench_status`: `/bench_pid_tuner/status`, `std_msgs/msg/String`, receipt time, no frequency sampling. Framework topics, test-fixture topics, and unrelated domain topics are outside these profiles.

#### Scenario: Late radar publisher without graph rescanning
- **WHEN** the service starts without radar publishers and `/fpv/radar/target` begins publishing during an active session
- **THEN** its preconfigured subscription can record messages without changing the catalog or scanning for new topics

#### Scenario: Unrelated topic
- **WHEN** another node publishes `/unrelated/debug` during a session
- **THEN** the recorder does not subscribe to or record that topic

### Requirement: Session boundaries retain authoritative control events

The recorder SHALL attempt to admit the initiating ON once when its session opens. It SHALL attempt to admit OFF and the final invalid target box before sealing that session. Repeated ON MUST NOT create another session. Repeated OFF MUST NOT create another invalid target box. Messages arriving after sealing MUST NOT enter the next session through an old session handle.

#### Scenario: OFF during blocked inference
- **WHEN** inference is still running and an established round receives OFF
- **THEN** OFF and the final invalid target box are offered before sealing without waiting for inference or disk writes, and late old-round submissions cannot enter a later session

#### Scenario: Delayed response in another module
- **WHEN** the external mission status publisher sends its stop response after the tracker has sealed the OFF session
- **THEN** that response is outside the recording interval and is not silently attached to a future session

### Requirement: Commands and observation boundaries are protected from sampling

Trigger, arm, offboard, mission-start, mission-state, tracker-state, radar-state, failsafe, gimbal-mode, and status-text entries SHALL retain every received active-session event without rate or byte sampling. Control commands SHALL default to full-rate recording. `bag.observations.max_hz` SHALL control sampling of ordinary target boxes. The final invalid OFF box SHALL bypass this limit.

#### Scenario: Brief state transition
- **WHEN** failsafe changes false/true/false within 5 ms during an active session
- **THEN** all three received messages are offered to bounded admission rather than frequency-filtered

#### Scenario: Sampled observation pair followed by OFF
- **WHEN** the recording policy selects one regular box and OFF arrives inside its sampling interval
- **THEN** the selected box and the final invalid box are both offered

### Requirement: Topic limits preserve room for control evidence

The recorder SHALL reserve 16 of its 256 slots and 1 MiB of its 64 MiB budget for protected control/state events and the final invalid OFF box. Ordinary entries SHALL have a default per-entry limit of 32 retained messages and 8 MiB. Images SHALL have limits of four messages and 32 MiB. Reserved and per-entry limits MUST NOT increase the global limits.

#### Scenario: Images saturate their allowance
- **WHEN** images occupy their per-entry limit but reserved capacity is available and OFF arrives
- **THEN** another image is rejected while OFF and its final invalid box remain eligible for reserved admission

## REMOVED Requirements

### Requirement: Admission is bounded and keeps observation pairs intact

**Reason**: A target box is admitted as one message.
**Migration**: Use single-box admission under the session admission limit.
