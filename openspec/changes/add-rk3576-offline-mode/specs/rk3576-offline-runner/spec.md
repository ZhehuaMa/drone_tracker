## Purpose

Execute the production detection-tracking pipeline on fully cached video and recorded ROS inputs using shared Online/Offline settings. Preserve the timing, publications, diagnostics, and identities needed to evaluate that execution later.

## ADDED Requirements

### Requirement: Online and Offline use the normal parameter format

The system SHALL accept execution.mode values Online and Offline in the normal ROS parameter file. Omission SHALL retain Online behavior. Offline-specific inputs and outputs SHALL extend that format. Models, tracking, camera geometry, and observation settings SHALL retain their existing shared fields.

#### Scenario: Switch the input environment
- **WHEN** a valid parameter file changes execution.mode from Online to Offline and supplies valid offline settings
- **THEN** the same shared model and tracking fields configure the recorded execution without a regression configuration

#### Scenario: Existing Online invocation
- **WHEN** an existing camera or video configuration omits execution.mode
- **THEN** its existing launch interface, device selection, parameter defaults, and startup behavior remain effective

### Requirement: Model replacement uses the shared model fields

Offline SHALL load models from the normal tracker model parameters. It SHALL record the effective model contents and resolved settings. It MUST NOT require a regression model bundle or inherit model choices from an old recording session.

#### Scenario: Replace the detector
- **WHEN** tracker.yolo_engine selects a different compatible detector in the shared file
- **THEN** the next Offline run loads that detector and records its checksum without changing code or a separate regression request

### Requirement: Prepare the entire video before playback

The runner SHALL decode and retain every frame of the input clip before timed playback. It SHALL preserve decoded dimensions and luminance pixels. It SHALL record preparation duration, frame count, and actual cache bytes separately from playback metrics.

#### Scenario: Preparation is slower than the clip
- **WHEN** a twenty-second clip requires forty-five seconds to decode
- **THEN** all frames are cached before playback and the recorded frame intervals still describe twenty seconds

### Requirement: Preparation failure prevents playback

Missing inputs, unsupported decoding, invalid frame times, changing dimensions, or cache allocation failure SHALL fail preparation. The runner MUST NOT silently shorten the clip, substitute footage, or fall back to decoding during timed playback.

#### Scenario: Cache allocation fails
- **WHEN** preparation cannot retain the final hundred frames
- **THEN** no timed frame is supplied and the failed run identifies the allocation failure

### Requirement: Input time alignment is explicit

The runner SHALL verify a mapping between video presentation times and the recorded ROS input timeline. Presentation time means when a frame belongs in video display order. It SHALL retain original frame identities and timestamps. It MUST NOT infer synchronization from filenames or nominal frame rate.

#### Scenario: Video and sensor clocks have no relation
- **WHEN** video times start at zero and historical IMU timestamps lack metadata or a supplied alignment
- **THEN** preparation reports missing clock alignment rather than treating the two zero points as equal

### Requirement: One offset rebases input timestamps

Rebasing means shifting recorded absolute times to the current run while preserving differences. At original start S0 and run start E0, each declared timestamp SHALL become E0 plus its original offset from S0. The runner SHALL retain both times and the mapping. It SHALL keep use_sim_time and use_history_timestamp false.

#### Scenario: Preserve frame and IMU separation
- **WHEN** S0 is 1000.000 seconds, an IMU sample is at 1000.095, and a frame is at 1000.100
- **THEN** their replayed timestamps are E0 plus 95 ms and E0 plus 100 ms respectively

### Requirement: Timestamp rewriting is declared per message type

Each accepted ROS adapter SHALL declare which absolute-time fields it rebases. Other payload fields and durations SHALL remain unchanged. Headerless messages SHALL retain their payload and use the declared recording timeline for scheduling. Missing required timestamps or unsupported field rules SHALL fail preparation.

#### Scenario: IMU payload preservation
- **WHEN** an IMU message is replayed
- **THEN** its declared header timestamp is rebased while its orientation, velocities, accelerations, covariance values, and frame identifier remain unchanged

### Requirement: Recorded auxiliary inputs traverse ROS

The runner SHALL publish selected recorded inputs on their normal resolved topics with their normal types and compatible delivery settings. It SHALL support recorded gimbal IMU, body IMU, odometry, and tracker triggers through typed adapters. It MUST NOT replace the production subscribers with direct callback injection.

#### Scenario: Recorded gimbal input
- **WHEN** a saved sensor_msgs/msg/Imu sample becomes due on /fpv/gimbal
- **THEN** a ROS publisher sends the rebased message and the production subscription receives it through its normal callback path

#### Scenario: Unrecognized selected topic
- **WHEN** a selected message type has no supported timestamp adapter
- **THEN** preparation identifies that topic and type before playback

### Requirement: Topic selection and readiness are controlled

The runner SHALL freeze its input topic list before playback. It SHALL reject conflicting publishers and input/output topic collisions in the isolated run. Required connections and initial retained or attitude samples SHALL be ready before the first dependent frame. Optional missing streams SHALL be reported explicitly.

#### Scenario: Archive includes historical outputs
- **WHEN** a source bag contains both selected gimbal inputs and old target_bbox messages
- **THEN** only selected inputs are replayed and old output boxes cannot enter the new output recording

### Requirement: The original input schedule advances independently

At original speed, the runner SHALL schedule frames and messages from one monotonic start. A monotonic clock measures elapsed time without system-clock corrections. Tracking delays SHALL NOT pause the schedule. The runner SHALL retain planned and actual supply times without retiming overdue inputs to conceal lateness.

#### Scenario: Tracking stalls
- **WHEN** one update takes 388 ms while frames are due every 16.667 ms
- **THEN** the supplier continues advancing and records actual supply outcomes during that update

### Requirement: Production frame selection remains observable

The pipeline SHALL retain its production latest-frame behavior. The run SHALL distinguish queue rejection, consumer skipping, inactive tracking intervals, and queued frames remaining at termination. Known absent output and missing evidence SHALL be distinguishable.

#### Scenario: Queue rejection and consumer skip
- **WHEN** one frame is rejected by a full queue and another accepted frame is later skipped for a newer frame
- **THEN** the run assigns separate outcomes to the two source identities

### Requirement: Cached frames retain independent lifetime

Cached pixels SHALL remain immutable during playback. Frames and read views SHALL retain ownership while tracking history, asynchronous detection, or recording uses them. Timed supply SHALL NOT allocate or copy a complete image. Cleanup SHALL NOT invalidate retained frame pixels.

#### Scenario: Detection outlives supply
- **WHEN** the supplier reaches the last frame while detection still holds an earlier frame
- **THEN** the earlier pixels remain valid until detection and every retained read view release them

### Requirement: Offline diagnostics are enabled by default

An Offline run SHALL start with the diagnostic service connected at basic level by default. It SHALL record diagnostics generated by this execution. Historical diagnostics SHALL NOT stand in for current-run evidence. Required startup recording failure SHALL prevent playback.

#### Scenario: Service cannot connect
- **WHEN** the diagnostic service is unavailable during preparation
- **THEN** playback does not start and the run records the startup failure

### Requirement: Observe publication completion separately for each topic

The run SHALL retain actual publication start, completion, and success or failure. It SHALL preserve source-frame time and observation reference time separately. Bbox and LOS, the camera-to-target direction, SHALL retain independent publication outcomes. Subscriber receipt and disk-write time MUST NOT replace publication completion.

#### Scenario: Distinct publication calls
- **WHEN** bbox publication completes at 1.080 seconds and LOS completes at 1.082 seconds
- **THEN** both endpoints remain available rather than assigning one shared completion time

### Requirement: Every produced pipeline output is retained

Offline SHALL retain all produced bbox, LOS, tracking-state, status-text, and enabled tracking-image messages without intentional sampling. Topic names and message payloads SHALL match the actual publication attempts. Failed attempts SHALL remain identifiable separately from successful publications. Framework topics are outside this output set.

#### Scenario: Image output is enabled
- **WHEN** the shared visualized_result setting produces thirty debug images
- **THEN** the Offline output capture accounts for all thirty images rather than applying the Online recorder's image sampling policy

#### Scenario: Image output is disabled
- **WHEN** visualized_result is false
- **THEN** output capture creates no additional images for evaluation

### Requirement: Output capture failure is visible

Output capture SHALL run independently of storage progress at publication time. Queue overflow, write failure, diagnostic loss, or incomplete close SHALL make the run incomplete. The run SHALL report offered, retained, written, and unwritten output counts. Online need_save and bag sampling settings MUST NOT disable mandatory Offline evidence.

#### Scenario: Storage stalls
- **WHEN** bounded output admission cannot retain a produced image
- **THEN** the run records the lost message and an incomplete result without waiting for disk progress inside the publication call

### Requirement: The saved run is self-contained evidence

Each run SHALL use a new output directory containing configuration and identity records, a frame map, replay events, output messages, current diagnostics, and completion evidence. The runner SHALL retain checksums and format versions. Existing runs and original input files MUST NOT be overwritten.

#### Scenario: Reuse an output directory
- **WHEN** the configured run directory already contains an earlier execution
- **THEN** startup fails before playback and the existing evidence remains unchanged

### Requirement: Finalization preserves failure and resource ownership

On EOF, cancellation, or ordinary failure, the runner SHALL stop input, finish owned tracking access, and close its recordings. It SHALL retain the ending reason and actual exit statuses. A missing completion record SHALL mean incomplete evidence. It MUST NOT submit fictitious frames to consume a final detector result.

#### Scenario: EOF with active detection
- **WHEN** input ends while detection is executing
- **THEN** cleanup waits for safe release and finalizes the real frame inventory without adding a synthetic update

### Requirement: Recorded controls retain round boundaries

The runner SHALL send tracking controls through the normal trigger topic. A configured recorded trigger stream SHALL be the sole trigger authority; otherwise the runner SHALL publish a start control after readiness. Recorded OFF/ON boundaries SHALL retain distinct round identities without rewinding the overall clip timeline.

#### Scenario: Recorded stop and restart
- **WHEN** a selected trigger stream stops tracking and starts it later in the same clip
- **THEN** intervening frames are identified as inactive and the new round uses the current clip position without old detection state

### Requirement: Existing tools remain independent

The change SHALL preserve the regression suite's files, public interfaces, and configuration behavior. The standalone sequential replay SHALL retain its own time and configuration contracts. Online SHALL retain its production recording and observation contracts.

#### Scenario: Run the regression suite after installation
- **WHEN** the existing regression entry receives an existing valid suite request
- **THEN** it does not require Offline parameters, artifacts, or the new evaluator
