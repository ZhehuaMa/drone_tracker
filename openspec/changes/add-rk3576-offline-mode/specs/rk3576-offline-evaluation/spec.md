## Purpose

Calculate reproducible metrics for one saved Offline execution without loading models or replaying inputs. Explain runtime behavior and tracking accuracy while preserving publication timing, frame identity, missing evidence, and uncertainty introduced by label interpolation.

## ADDED Requirements

### Requirement: Evaluate exactly one saved run

The evaluator SHALL accept one Offline run and optional analysis settings. It SHALL calculate only that run's metrics. It MUST NOT compare runs, manage baselines, aggregate repeated runs, or produce cross-run performance decisions.

#### Scenario: Two run directories are supplied
- **WHEN** an invocation supplies reference and candidate run directories
- **THEN** the evaluator rejects the invocation rather than calculating differences

### Requirement: Evaluation is independent of execution

The evaluator SHALL read saved outputs, replay records, diagnostics, and configuration snapshots. It MUST NOT start the pipeline, load model weights, require NPU access, or modify the run. Each evaluation SHALL use a new destination.

#### Scenario: Recalculate metrics on a host
- **WHEN** an intact run is copied to a host without its model files or an NPU
- **THEN** supported metrics can be recalculated from saved evidence without model execution

### Requirement: Validate evidence before authoritative metrics

The evaluator SHALL verify supported format versions, checksums, run identity, completion, diagnostic sequence continuity, and required event pairs. Incomplete evidence SHALL remain visible. Affected metrics SHALL be unavailable rather than reconstructed from guesses or successful zero values.

#### Scenario: Missing detector completion
- **WHEN** a detector start has no corresponding completion or documented terminal outcome
- **THEN** the report identifies the gap and withholds the affected duration

### Requirement: Join outputs by exact identity

The evaluator SHALL associate source frames, updates, requests, and observations by recorded identities and verified clock mapping. It MUST NOT match outputs to the closest publication time or substitute integer display boxes for published floating-point boxes.

#### Scenario: Delayed output
- **WHEN** frame A's capture-time box is published after frame B's scheduled time
- **THEN** A's box remains associated with A rather than being scored against B

### Requirement: Keep measurement times distinct

Source-frame time SHALL identify the input image. Observation reference time SHALL identify the time described by the box. Successful publication completion SHALL be the latency endpoint. Bbox and LOS SHALL retain separate endpoints. Bag indexing, disk writes, and subscriber receipt MUST NOT replace them.

#### Scenario: Prediction and publication differ
- **WHEN** a frame belongs to 1.000 seconds, its box describes 1.020, and publication completes at 1.080
- **THEN** source-to-publication latency is 80 ms and observation-reference lag is 60 ms using the recorded monotonic mapping

### Requirement: Report both supply and source latency

The evaluator SHALL calculate source-to-publication latency from scheduled source time. It SHALL calculate supply-to-publication latency from actual frame supply. Both SHALL end at successful publication completion and retain their source identities.

#### Scenario: Late frame supply
- **WHEN** a frame is scheduled at 1.000 seconds, supplied at 1.010, and published at 1.080
- **THEN** source latency is 80 ms and supply latency is 70 ms

### Requirement: Calculate output continuity metrics

The evaluator SHALL report total, valid, and invalid bbox publication counts, valid-publication ratio, longest known invalid interval, longest publication gap, and initial no-output duration. Validity SHALL require a successful call, valid tracking evidence, finite coordinates, and positive box dimensions.

#### Scenario: No output during a complete window
- **WHEN** an intact two-second analysis window has no frame publications
- **THEN** its longest publication gap is two seconds and its publication ratio has no denominator

### Requirement: Separate observation and control evidence

The evaluator SHALL report LOS publication and validity counts, observation suppression, and OFF notifications separately. Control notifications SHALL be excluded from frame-output ratios, publication gaps, frame scores, and throughput.

#### Scenario: Final invalid OFF pair
- **WHEN** ninety frame observation pairs are followed by one OFF notification pair
- **THEN** frame publication counts remain ninety and the notification is counted separately

### Requirement: Calculate processing and request metrics

The evaluator SHALL calculate update count, throughput and duration; detector execution and inference counts; request acceptance, rejection and reasons; queue wait; result reads, overwrites, cancellations and replacements; and source-to-result-consumption age. Required identity or timing gaps SHALL be reported.

#### Scenario: Replaced unstarted request
- **WHEN** an accepted pending request is replaced before inference starts
- **THEN** replacement is counted without inventing an inference call or a no-target result

### Requirement: Calculate recovery metrics from recorded events

The evaluator SHALL report actual target-clear reasons, recovered and unrecovered counts, clear-to-valid-publication duration, initialization outcomes and durations, and catch-up counts and durations. Catch-up means processing cached follow-up frames after initialization. Nested work SHALL NOT be added twice to update duration.

#### Scenario: Partial catch-up success
- **WHEN** a recorded catch-up phase attempts twenty-four steps with two failures
- **THEN** the report retains twenty-four attempts, twenty-two successes, two failures, and their measured durations

### Requirement: Calculate input and preparation metrics

The evaluator SHALL report preparation duration, cached frame count and bytes, available memory observations, supply lateness, and frame dispositions. Planned, supplied, enqueued, rejected, skipped, inactive, unsupplied, and termination-residual frames SHALL remain distinguishable.

#### Scenario: Consumer skips a supplied frame
- **WHEN** a supplied and enqueued frame is discarded in favor of a newer frame
- **THEN** it contributes to consumer skipping rather than being reported as an unsupplied input

### Requirement: Use explicit within-run statistics and windows

Each metric SHALL retain its version, unit, analysis window, sample count, and availability. Duration summaries SHALL include mean, minimum, maximum, P50, P95, and P99 using nearest-rank percentiles. Throughput SHALL use actual call count per elapsed window duration.

#### Scenario: Twenty duration samples
- **WHEN** complete duration samples are the integers from one through twenty milliseconds
- **THEN** P50 is 10 ms, P95 is 19 ms, and P99 is 20 ms

#### Scenario: A call crosses the window boundary
- **WHEN** a 388 ms update starts one millisecond before a window ends
- **THEN** the window retains that complete duration rather than clipping it to one millisecond

### Requirement: Accept verified optional single-target labels

The evaluator SHALL accept optional frame labels identifying one tracked target or explicit absence per frame. It SHALL verify frame order, dimensions, timestamps, target identity, and label content identity against the input map. Labels SHALL NOT be required for operational metrics.

#### Scenario: No annotation file
- **WHEN** a complete run has no labels
- **THEN** operational metrics are produced and accuracy metrics identify their missing-label reason

### Requirement: Preserve box geometry and size

The evaluator SHALL use continuous floating-point box edges. Inclusive pixel endpoints SHALL be normalized by adding one to right and bottom. IoU means intersection area divided by union area. Center error SHALL use the distance between box centers in pixels.

#### Scenario: One-pixel annotation
- **WHEN** an inclusive label is [10,20,10,20]
- **THEN** its continuous edges are [10,20,11,21] and its area is one square pixel

### Requirement: Score capture-time boxes on the complete frame inventory

Capture-time scoring SHALL retain one row per source frame in the evaluated tracking interval. Known skips, suppressed publication, invalid boxes, and misplaced valid boxes SHALL remain distinct. Known visible frames without a valid output SHALL remain misses. Missing required evidence SHALL NOT be treated as a known miss.

#### Scenario: One good box and one skipped visible frame
- **WHEN** two labeled visible frames contain one published box with IoU 0.62 and one known skip
- **THEN** success is one of two at 0.50 and zero of two at 0.75

### Requirement: Calculate capture-time accuracy with explicit denominators

The evaluator SHALL report visible and absent counts, visible-box coverage, visible-frame success at IoU 0.50 and 0.75, box placement success at both cutoffs, center error, and false-track rate. Each ratio SHALL retain its numerator and denominator.

#### Scenario: Coverage and placement differ
- **WHEN** one hundred visible frames contain eighty valid boxes and sixty hits at IoU 0.50
- **THEN** coverage is 80 percent, placement success is 75 percent, and visible-frame success is 60 percent

#### Scenario: No absent frames
- **WHEN** all labeled frames contain the target
- **THEN** false-track rate is unavailable because its denominator is empty

### Requirement: Calculate acquisition and visible miss intervals

At each overlap cutoff, capture-time scores SHALL report initial acquisition, reacquisition after labeled absence, and longest visible miss intervals using source time. Intervals without a hit SHALL retain their observed duration and ending status. Window truncation SHALL remain explicit.

#### Scenario: Target never reacquired
- **WHEN** a visible interval ends without a hit at IoU 0.75
- **THEN** the report retains a reacquisition-without-hit interval and does not invent a successful recovery time

### Requirement: Evaluate predictions at their observation reference time

Predicted boxes SHALL be scored against ground truth at their declared observation reference time after reversing the run's timestamp mapping. Publication time SHALL NOT select the label. Capture-time frame metrics and predicted-observation metrics SHALL remain separate.

#### Scenario: Pose-time prediction
- **WHEN** an update based on a 1.000-second frame publishes a prediction for 1.020 seconds at 1.080
- **THEN** prediction accuracy uses ground truth at 1.020 seconds and latency still ends at publication completion

### Requirement: Interpolate box position and dimensions in version one

For t between adjacent valid labels at t0 and t1, interpolation version 1 SHALL use a=(t-t0)/(t1-t0). It SHALL linearly interpolate left, top, right, and bottom independently. Width and height SHALL therefore change linearly too. Coordinates SHALL NOT be rounded before scoring.

#### Scenario: Target moves and changes size
- **WHEN** continuous boxes are [100,50,140,90] at 1.000 seconds and [120,60,180,140] at 1.040
- **THEN** the label at 1.020 is [110,55,160,115], with width 50 and height 60

### Requirement: Interpolation respects label support and visibility

An exact labeled time SHALL use its exact label. Interpolation SHALL use only adjacent source frames with valid labels for the same target and dimensions. Two absent endpoints SHALL imply absence between them. Mixed visibility, missing labels, known cuts, and identity changes SHALL be unscorable intervals. Extrapolation SHALL be prohibited.

#### Scenario: Presence changes to absence
- **WHEN** the target is present at 1.000 seconds and absent at the next frame at 1.040
- **THEN** a prediction at 1.020 is marked visibility-transition-unresolved rather than assigned a shrinking box

#### Scenario: Prediction exceeds the labeled end
- **WHEN** a reference time is later than the last annotation
- **THEN** the score is unavailable without holding or extrapolating the final box

### Requirement: Retain interpolation evidence and prediction coverage

Each predicted score SHALL record its observation identity, reference time, bounding label frames, interpolation weight, geometry, and policy version. Reports SHALL count exact, interpolated, and unscorable observations. Prediction accuracy SHALL use explicitly stated observation denominators and MUST NOT stand in for all-frame capture-time success.

#### Scenario: Some predictions cannot be labeled
- **WHEN** ten predictions contain six interpolated matches, two exact matches, and two unresolved visibility transitions
- **THEN** the report retains all ten rows and identifies eight scorable observations and two unresolved ones

### Requirement: Interpolation never manufactures pipeline results

Interpolation SHALL apply only to ground-truth geometry. It MUST NOT fill skipped outputs, synthesize predictions, interpolate output validity, or use labels to alter the saved run. Capture-time accuracy without capture-time output evidence SHALL remain unavailable.

#### Scenario: Predicted run has no capture-time boxes
- **WHEN** saved observations describe later pose times and no capture-time boxes were recorded
- **THEN** prediction scores are calculated where supported and capture-time placement metrics remain unavailable

### Requirement: Reports preserve uncertainty and original evidence

The evaluator SHALL produce versioned metrics, detailed scoring rows, and an English report with analysis settings and input checksums. Zero events, empty denominators, incomplete evidence, and unsupported ground truth SHALL have distinct statuses. Existing run and evaluation artifacts MUST NOT be overwritten.

#### Scenario: Re-evaluate with another analysis window
- **WHEN** the same run is evaluated with a different valid window
- **THEN** a new evaluation directory records those settings while the original execution and earlier report remain unchanged
