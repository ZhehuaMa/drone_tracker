## MODIFIED Requirements

### Requirement: 流式视频分段可独立读取

Segments SHALL default to 60 seconds (range 10 through 600), start with the first independent frame at or after the cut and decode without a final index or previous segment. Each MOV SHALL store its initial capture microseconds in Artist and use segment-relative presentation timestamps. Per-frame metadata SHALL retain session-relative timing and complete byte boundaries.

#### Scenario: 跨段读取
- **WHEN** a second segment begins
- **THEN** it decodes independently from its first sample

#### Scenario: Defaults and gaps
- **WHEN** no codec or quality is configured and captures are 40 ms apart
- **THEN** hardware quality 90 MOV preserves the 40 ms difference even after dropped inputs

#### Scenario: Recording starts without a bitrate override
- **WHEN** the service restarts with h264
- **THEN** independent .ts segments use 90 Mbps unless overridden, for example with 12000000 bit/s

#### Scenario: Recording starts with an explicit bitrate
- **WHEN** h264 uses recording.bitrate_bps=12000000
- **THEN** the encoder targets 12 Mbps

#### Scenario: Invalid settings
- **WHEN** the codec is unknown or JPEG quality is zero or above 100
- **THEN** configuration fails before encoding

#### Scenario: 文件尾被截断
- **WHEN** a segment is truncated during a frame
- **THEN** earlier complete frames remain readable in the independent prefix

### Requirement: 异常结束保留原件并明确恢复边界

Inspection SHALL preserve original files, distinguish incomplete sessions through completion markers and report missing or truncated records and commit boundaries separately without blocking camera startup. It MUST NOT rewrite or transcode recordings or claim decode success from prefix checks. Both formats SHALL retain timing for offline replay. The dedicated MJPEG input need not support H.264.

#### Scenario: 未完成会话重新启动
- **WHEN** an incomplete TS or MOV and truncated frame log remain
- **THEN** recording creates a fresh directory and inspection distinguishes complete records, unknown tail and last commit

## ADDED Requirements

### Requirement: Hardware codec selection
Enabled recording SHALL default to Rockchip hardware MJPEG (one independent JPEG per frame) in fragmented MOV files with recording.jpeg_quality from 1 through 100, default 90. Startup recording.codec SHALL accept only mjpeg and h264. Invalid settings or hardware failures SHALL fail explicitly without software fallback.

#### Scenario: H.264 keyframes
- **WHEN** H.264 is selected
- **THEN** MPEG-TS uses a positive bitrate (default 90000000), no B frames and verified independent keyframes (IDR) requested about once per second. Its two-second IDR deadline starts with qualified input, excludes warmup and cannot be reset by rejection.

### Requirement: Live codec comparison
Validation SHALL compare matched short intervals per codec on the same development board with tracking, diagnostics, ROS topic capture, display and board resource monitoring enabled. It SHALL report timing offsets, drops, service impact, storage use and limits of the evidence.

#### Scenario: Check shared timeline
- **WHEN** a saved frame also appears in diagnostics and a frame-stamped ROS message
- **THEN** decoded timing agrees within container precision and the original capture time matches across records, with receipt-only topics assessed separately
