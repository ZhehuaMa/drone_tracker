# Spec Delta

## MODIFIED Requirements

### Requirement: 原帧间隔及姿态使用同一时间基准

Runs SHALL preserve verified source start time, initial frame offset, and all frame intervals. Standalone runs SHALL require frame times. Legacy pose-driven runs SHALL also require their pose timeline and initial pose. Samples MUST NOT be used before their recorded time. Missing or invalid required timing SHALL be reported.

#### Scenario: 非零首帧与姿态同步

- **WHEN** a box-only fixture starts with a frame 15,721 microseconds after the selected origin
- **THEN** the runner keeps that offset and uses the frame time for its box

#### Scenario: 整段录像缺少必要姿态

- **WHEN** a paired-protocol reference needs an initial pose but its recording is missing that sample
- **THEN** the reference is rejected with the missing input identified and no synthetic pose is used

#### Scenario: A standalone fixture has no pose track

- **WHEN** the same valid video and frame times are run under the standalone box protocol without pose data
- **THEN** the absence is reported, and box prediction and frame scoring remain available

### Requirement: 测试入口与生产契约隔离

The real-time regression runner SHALL use the deployed tracking and target-box publication paths with real models. It SHALL follow the production box type, precision, time, delivery settings, and four state values. Tests SHALL run independently of production services. A test-specific fixture reader MUST NOT expand production video codecs. The sequential replay entry point SHALL retain its frame schedule and configuration compatibility.

#### Scenario: 原顺序回放保持兼容

- **WHEN** a maintainer runs an existing `rk3576_tracker_replay` configuration
- **THEN** it retains its frame ordering and pacing without requiring new case fields

### Requirement: 实际发布与预测时间分别统计

The report SHALL retain input frame time, message timestamp, and actual box publication-call times. Frame publication spacing SHALL use the monotonic completion timestamp. Publication latency, invalid boxes, and suppressed or missing publications SHALL be observable separately. Historical `prediction_us` retains the meaning of its recorded format. Successful publication calls MUST NOT be treated as subscriber receipt.

#### Scenario: 长调用导致消息时间早于发布

- **WHEN** the frame and box are stamped 14.486205 s and the call returns at about 14.874 s
- **THEN** the report retains both times and shows the corresponding latency

#### Scenario: 相同参考时间被抑制

- **WHEN** 10 of 100 consumed updates have suppressions for repeated box time
- **THEN** the report can distinguish 100 consumed frames, 90 frame box publications, and 10 suppressions

### Requirement: 不同版本先检查可比条件

Formal comparison SHALL require matching case content, runtime conditions, observation protocol, and metric definitions. Different model or algorithm settings require separate groups. Only a frozen CPU affinity treatment can allow declared placement differences. Protocol changes SHALL be reported and compared descriptively without a same-protocol pass claim.

#### Scenario: Formal comparison uses a matched pair of runs

- **WHEN** an operator requests a same-condition result for two source revisions
- **THEN** compare pixels, input preparation, timestamps, frame range, pose evidence where applicable, model and algorithm settings, board, runtime and driver, dependencies, CPU policy, workload, run budget, analysis window, observation settings, image delivery, bag policy, and metric definitions
- **AND** the report identifies any missing identity, matches case content independently of list position, and allows a frozen affinity treatment only for its declared placement differences

#### Scenario: 新模型与旧模型比较

- **WHEN** fixtures match but reference and candidate model checksums differ
- **THEN** the report identifies the difference and withholds a formal code comparison

#### Scenario: 同名用例改变区间

- **WHEN** the reference uses [55,75) and the candidate uses [55,70)
- **THEN** the report identifies the changed range and withholds a formal same-case comparison

#### Scenario: 旧默认与新默认不同

- **WHEN** a historical reference uses integer processing-time boxes or capture-time box/LOS pairs and the candidate publishes standalone capture-time floating-point boxes
- **THEN** reports retain the legacy identity, show each protocol's metrics, and withhold a same-protocol pass claim

#### Scenario: 未声明亲和性差异

- **WHEN** CPU policy differs in an ordinary comparison
- **THEN** the difference is reported without inferring an affinity experiment

#### Scenario: 已声明实验仍有其他变化

- **WHEN** the frozen treatment allows CPU 5 for tracking but queue capacity or model checksum also differs
- **THEN** the report rejects the formal comparison and identifies the undeclared difference

### Requirement: Version comparisons preserve measurement compatibility

The report SHALL identify request-disposition, metadata-availability, and observation metric versions. Missing historical fields and removed current fields SHALL be marked unavailable. Existing metrics SHALL retain their definitions unless a new version declares the difference. The reader SHALL reject unknown formats explicitly and MUST NOT infer precise floating-point boxes from integer display coordinates.

#### Scenario: Reference predates metadata availability records

- **WHEN** the reference records history misses but does not record independent comparison metadata availability
- **THEN** that field is unavailable and the report does not invent successful metadata lookups

#### Scenario: 旧日志没有 LOS 证据

- **WHEN** the reader processes old format-1 diagnostics, archived paired diagnostics, and a standalone box run
- **THEN** each is decoded under its own protocol and LOS is unavailable in formats where it was absent

### Requirement: OFF 通知与帧结果分开统计

The final invalid box SHALL be identified as a control event with the current round identity and its publication-call evidence. It MUST NOT acquire a fabricated frame identity. Frame box validity, publication spacing, and throughput MUST NOT include that control event. Repeated OFF deduplication SHALL be verifiable. OFF or a gap in publication MUST NOT be reported as algorithmic target loss.

#### Scenario: 一轮最后的停止通知

- **WHEN** a round publishes 90 frame boxes and attempts one invalid control box at OFF
- **THEN** the frame publication count remains 90 and the control publication is reported separately

## ADDED Requirements

### Requirement: Standalone box observations remain independently auditable

The evidence SHALL preserve the round, observation identity, nanosecond message timestamp, floating-point box, validity, and start and outcome of the publication call. Repeated and backward timestamp suppression SHALL have distinct evidence from a publication failure. EOF, exceptions, and gaps SHALL remain visible.

#### Scenario: A consumed frame publishes one box

- **WHEN** a consumed frame generates one valid box and its publisher returns successfully
- **THEN** the report can reconstruct the exact floating-point box and count one completed publication call
- **AND** the call completion alone provides no subscriber receipt evidence

## REMOVED Requirements

### Requirement: 成对观测证据可按话题重算

**Reason**: New runs publish a standalone box.
**Migration**: Read the standalone observation evidence for new runs and use the historical pair format for archived runs.
