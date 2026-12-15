# RK3576 tracking regression delta

## ADDED Requirements

### Requirement: Optional frame labels are verified with the recording

A case SHALL accept optional `ground_truth.labels` as newline-delimited JSON. For a labeled excerpt it SHALL accept `ground_truth.video` and the zero-based `ground_truth.source_start_frame` together. Preparation SHALL verify the mapping by frame order, dimensions, presentation timestamps, and decoded luminance pixels. The suite SHALL require exactly one matching label row for each selected source frame.

#### Scenario: Full recording and excerpt
- **WHEN** a label file describes the full source recording and only `ground_truth.labels` is supplied
- **THEN** label frame zero maps to source frame zero

#### Scenario: Verified nonzero excerpt
- **WHEN** a labeled video starts at source frame 120 and the selected source frames are 122 through 126
- **THEN** the fixture includes label rows 2 through 6 only and records both source and fixture frame identities

#### Scenario: Unproven excerpt
- **WHEN** an excerpt has the same frame count as the expected source span but different luminance pixels or presentation timing
- **THEN** fixture preparation fails before the case can run

#### Scenario: Missing or duplicate frame row
- **WHEN** a label file omits a selected frame or repeats an index
- **THEN** fixture preparation fails and identifies the invalid input

### Requirement: An empty label row records balloon absence

Each label row SHALL provide a zero-based `frame_index`, clip-relative `timestamp_seconds`, and `ground_truth` array. An empty array SHALL mean the balloon was absent. A present frame SHALL contain one `balloon` box in `bbox_xyxy_inclusive` format. Coordinates SHALL include both endpoint pixels and lie inside the frame. The suite SHALL reject malformed labels and multi-object rows. Scoring SHALL use box annotations.

#### Scenario: One-pixel target and a negative frame
- **WHEN** one row contains the balloon box `[10,20,10,20]` and the next row contains `ground_truth: []`
- **THEN** the first row supplies a one-pixel box and the second supplies a target-absent frame

### Requirement: Verified labels are reproducible scoring inputs

The prepared fixture SHALL retain the selected labels, their validated frame mapping, and checksums for the label inputs and derived labels. Both cohorts of a comparison SHALL use the same label and scoring identities. The scoring identity SHALL identify the formulas and matching rules. Missing or altered required evidence SHALL prevent formal scored comparison.

#### Scenario: Labels change after preparation
- **WHEN** the label rows in an existing fixture are edited without regenerating the recorded fixture
- **THEN** validation reports the checksum mismatch before replay and the fixture cannot produce qualified results

#### Scenario: Different annotation versions on each side
- **WHEN** two qualified run sets differ in their label or scoring identity
- **THEN** the comparison reports the differing identity and marks the case incomparable

### Requirement: Score the published box for the labeled source frame

Scored runs SHALL use capture-time floating-point box observations from completed publish calls. The suite SHALL join evidence by the source frame identity and retain one per-frame scoring record. Known skipped frames, suppressed publications, invalid boxes, and misplaced valid boxes SHALL have distinct outcomes. The suite SHALL exclude OFF control messages. Ambiguous or missing required diagnostics SHALL disqualify the scored run.

#### Scenario: Delayed publication and a skipped frame
- **WHEN** frame A's box is published after the capture time of frame B and B is recorded as skipped
- **THEN** A's box is scored on A and B has a skipped-frame outcome

#### Scenario: Incomplete publication diagnostics
- **WHEN** a required observation payload or publication record is missing
- **THEN** the run is ineligible for formal scored comparison and the report identifies missing evidence

### Requirement: Visible-frame success uses two overlap cutoffs

Intersection over union (IoU) is the area shared by two boxes divided by the area covered by either box. The suite SHALL independently count visible frames with IoU at least 0.50 and at least 0.75. Each rate SHALL divide its hits by all selected visible frames in the window. Visible frames with a known missing box SHALL be misses. The suite SHALL report each cutoff's hits, denominator, and rate.

#### Scenario: Partial overlap and a skipped visible frame
- **WHEN** two selected frames contain a balloon, one has a valid box with IoU 0.62, and the other is skipped
- **THEN** success is 1 of 2 at 0.50 and 0 of 2 at 0.75

### Requirement: Coverage, placement, and false tracks have separate denominators

The suite SHALL report valid-box coverage over visible frames. For visible frames with valid boxes, it SHALL report overlap success at both cutoffs and center error in pixels. For absent frames, it SHALL report the rate of valid published boxes over all absent frames. A rate with an empty denominator SHALL be unavailable with a reason.

#### Scenario: Mixed visibility with a false track
- **WHEN** two frames are labeled absent and only the first has a valid box
- **THEN** the false-track rate is 1 of 2 and neither frame enters a visible-frame metric

#### Scenario: Continuous visibility
- **WHEN** every frame in a window is labeled visible
- **THEN** the window reports visible-frame scores and marks the false-track rate unavailable

### Requirement: Acquisition is measured against labeled visibility

At each IoU cutoff, the suite SHALL measure time from the start of each continuous visible interval to its first hit. It SHALL distinguish initial acquisition from reacquisition after confirmed absence. It SHALL report visible miss streaks. Durations SHALL use source timestamps and report intervals that end without a hit. Publication latency SHALL remain a separate measurement.

#### Scenario: Balloon returns
- **WHEN** a balloon returns at source time 1.000 seconds and the first valid box with IoU of 0.75 follows at 1.032 seconds
- **THEN** the first hit ends the reacquisition period at both cutoffs after 32 milliseconds if no earlier box passed either cutoff

#### Scenario: No hit before the end of visibility
- **WHEN** a visible interval ends without a hit at 0.75
- **THEN** the suite reports an interval without acquisition at 0.75 and retains its observed duration

### Requirement: Runs can select a verified model bundle

The suite SHALL accept an optional `run.model_bundle` manifest of the detector and three NanoTrack files. Each of the four unique model roles SHALL declare a file path and SHA-256 checksum. The suite SHALL verify the effective files before timing starts and SHALL record their checksums in the run's comparison identity. The recording's model identities SHALL remain traceable. The existing board loaders SHALL determine model compatibility.

#### Scenario: Replacement detector on the existing fixture
- **WHEN** a complete bundle specifies a new compatible YOLO model with a matching checksum and the three recorded NanoTrack models
- **THEN** the suite runs the new YOLO model on the original fixture and records the effective checksums

#### Scenario: Omitted bundle
- **WHEN** the run does not specify a model bundle
- **THEN** the run selects the recorded models and can relocate identical model files through the existing `model_paths` setting

#### Scenario: Invalid model input
- **WHEN** a role is missing, a file changes after declaring its checksum, or a selected bundle cannot load on RK3576
- **THEN** replay never starts and the round records a model input or compatibility failure

### Requirement: Explicit model comparisons isolate declared model changes

The suite SHALL accept an explicit model comparison containing both expected bundle manifests and the exact changed roles. Every round SHALL match its side's declared model checksums. At least three independent qualified rounds per side and case SHALL use the same build and other conditions. An unexpected difference SHALL make the result incomparable and identify the field. A case MUST NOT combine model comparison and a CPU affinity experiment.

#### Scenario: YOLO-only comparison
- **WHEN** three qualified reference and three qualified candidate rounds use the same build, fixture, labels, settings, and board and replace only the declared YOLO role
- **THEN** the comparison identifies both bundles and reports per-clip runtime and scoring deltas

#### Scenario: Unexpected tracker or model change
- **WHEN** the comparison declares a YOLO-only swap and the candidate also changes a NanoTrack role or a tracker parameter
- **THEN** the comparison identifies the extra change and is incomparable

#### Scenario: Fewer than three qualified rounds
- **WHEN** one model cohort has two qualified rounds and a failed third round
- **THEN** the comparison retains the failure and provides no formal model delta for the case

#### Scenario: No model comparison declaration
- **WHEN** an ordinary code comparison has different effective model checksums on its two sides
- **THEN** it reports the model difference and marks the runs incomparable

## MODIFIED Requirements

### Requirement: 无人工标注时只评价运行行为

A valid box has a completed publish call, a valid tracking flag, finite coordinates, and positive width and height. The suite SHALL report the valid-message ratio, periods of invalid output, clear and recovery counts, and their causes. The suite SHALL generate operational metrics without manual target labels. It SHALL report tracking accuracy only for cases with verified ground truth. Model confidence or overlap between model outputs MUST NOT substitute for labels.

#### Scenario: 框持续但没有标注
- **WHEN** the candidate valid-box ratio rises on a case without manual target labels
- **THEN** the report shows more valid output and withholds claims about accuracy and false tracks

### Requirement: Controlled evaluation includes costs of the new arbitration

Code comparisons SHALL hold the cases, effective models, tracker settings, board, runtime, driver, and run qualification rules fixed. A declared model comparison SHALL hold the same conditions fixed except for the declared model roles. Reports SHALL include output continuity, publication intervals, recovery work, request latency, superseded request counts, and process memory. Unlabeled recordings MUST NOT substantiate accuracy or ground-truth loss recognition latency.

#### Scenario: More valid output with unchanged watchdog
- **WHEN** a candidate raises the valid output ratio while unusable results keep resetting the existing watchdog
- **THEN** the report records both observations and makes no claim about bounded confirmation age or correct tracking
