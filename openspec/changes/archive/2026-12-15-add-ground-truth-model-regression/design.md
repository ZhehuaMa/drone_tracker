# Design

## Context

The real-time suite can count published boxes and record inference time. It needs verified labels to determine whether a box falls on the balloon and a deliberate way to run new weights on the same recording. A fixture is the prepared, checksummed input directory for a case. The suite already preserves the source frame map and recorded gimbal attitude. The new features add inputs to that workflow. See [Proposal](./proposal.md) and [Requirements](./specs/rk3576-tracking-regression/spec.md).

## Goals / Non-Goals

**Goals**

- Prepare each labeled case once and use it in both cohorts with auditable annotation, observation, and model identities.
- Keep scoring outside the measured replay interval and preserve the existing run qualification rules.

**Non-Goals**

- Test data curation, repair of gimbal recordings, segmentation-mask scoring, and multi-target association are outside this change.
- Production algorithm, frame supplier, tracking interfaces, and model backend contracts are outside this change.

## Decisions

### Bind labels to the archived video during fixture preparation

A case can name a JSONL label file, with one JSON record per line. For a labeled excerpt, the case also names that excerpt's video and the source frame where it starts. Match its entire frame span against the archive before freezing the selected rows. Comparing a filename or frame count alone would allow wrong footage to pass. The archive remains the replay source and provides the original frame logs and gimbal data.

1. Parse `clips[].ground_truth` in `configuration.py`. Resolve paths relative to the suite YAML, include them in path conflict checks, and accept the example below. Supplying `video` and `source_start_frame` together selects excerpt mode. Without those fields, the labels describe `source.video` directly.
2. Verify contiguous zero-based label indices and one row per labeled video frame. Derive relative frame time from presentation timestamps, which identify when frames appear in display order. Compare using the container's integer ticks and rational time base. Allow only the label's decimal rounding for the label check and representable container timestamp rounding for matching the excerpt to the source. For example, a 90 kHz tick at 0.016666666… seconds can be written as `0.016666667` in a label. Verify dimensions and decoded luminance hashes in order. Keep the capture timestamps from the recording logs for replay.
3. Require every selected source frame to have a matching label row. A row with an empty `ground_truth` array means absent. A row with one `label: balloon` entry means present. Validate `bbox_xyxy_inclusive` and preserve a one-pixel annotation as an area of one square pixel. Record the SHA-256 checksums of the original inputs and the normalized selected labels in the fixture manifest. Verify the frozen data again before use.
4. Use the stored selected labels for run, freeze, and compare. The normalized record links the label index to the source and fixture frame IDs. Include normalized label content and scoring-rule identity in comparability. Keep source paths as provenance so relocating equal content does not alter the results.

Example case fields for a labeled excerpt at the start of an archive:

```yaml
frame_selection_interval:
  start_seconds: 0
  end_seconds: 10.013475
ground_truth:
  video: data/20261117-1613-01.mp4
  labels: data/20261117-1613-01.jsonl
  source_start_frame: 0
```

The verified interval for that recording ends immediately before the first unlabeled source frame. A nonzero `source_start_frame` works the same way when the archive is cut from a different position. Segment masks may accompany the input annotation and are ignored by box scoring.

### Score capture-time boxes from the completed run

Score the same production box the suite already records. An alternative would score internal tracker estimates or pair by the nearest publication time. Those estimates and timestamps can differ from the published box or its source image. Reusing `collect.py` and `metrics.py` evidence keeps the metric reproducible without work in timed frame supply or tracking.

1. Require capture-time floating-point observations for scored runs and record the effective observation mode. Use the existing observation validity contract and successful box publication evidence. Join by the exact frame identity and check the observation reference, using the suite's existing identity mapping. Keep control notifications outside the join.
2. Write one scoring row per selected frame in a versioned table. It records source and fixture IDs, frame time, target presence, label box, published box where applicable, overlap, center error, publication evidence and outcome. Distinguish known frame skips, suppressed publication, invalid publication, and misplaced valid boxes. A known frame without a valid box is a visible miss when the label says present. Missing or ambiguous required evidence disqualifies the round.
3. Calculate tracking metrics over the full interval and each configured analysis window on the source timeline. Convert the inclusive annotation `[x1,y1,x2,y2]` to edges `[x1,y1,x2+1,y2+1]`. Compare against the published floating-point box using intersection over union (IoU), the shared area divided by the area covered by either box. Calculate coverage over all present frames and placement rates at 0.50 and 0.75 over present frames with valid publications. Center error is the Euclidean distance between the two box centers in pixels. Calculate false-track rate over absent frames. Report the numerator, denominator and reason for unavailable values.
4. For each cutoff, find the first correct box in each consecutive visible interval. Use initial acquisition for the first visible interval and reacquisition for later intervals following labeled absence. Use the source timeline, flag visibility or miss intervals clipped by an analysis boundary, and preserve observed durations for intervals without a hit. Report the longest visible miss streak at each cutoff. Keep the existing frame-to-publish latency metric alongside these results.
5. Retain the scoring rows and metric descriptors with the run's integrity checks. Carry those metrics and their availability through freeze and comparison. Keep label-free cases on the existing operational metric path.

For a visible frame with IoU 0.62 followed by a skipped visible frame and an absent frame with a valid box, the report shows 50% visible-frame success at 0.50, 0% at 0.75, 50% coverage, and one false track in one absent frame. Both cutoffs use the same visible-frame denominator.

### Select and verify the effective model files per run

A versioned manifest is the source of truth for an explicit model selection. Put the manifest in `run.model_bundle`. It maps each model role to `path` and `sha256`. Paths in the manifest are relative to that manifest. Require a complete selection so an incomplete override cannot accidentally inherit a different recorded model on a later case.

```yaml
schema_version: 1
models:
  tracker.yolo_engine: {path: yolo.rknn, sha256: "<64 lowercase hex characters>"}
  tracker.nano_template_backbone: {path: template.rknn, sha256: "<64 lowercase hex characters>"}
  tracker.nano_search_backbone: {path: search.rknn, sha256: "<64 lowercase hex characters>"}
  tracker.nano_head: {path: head.rknn, sha256: "<64 lowercase hex characters>"}
```

Keep the recording's models in `algorithm.yaml` as provenance and the default. Replacing that file to select a model would change the fixture and obscure the experiment. Use the existing location-only `model_paths` in a run that selects the recorded models. Reject combining it with `run.model_bundle` so each selected file has one path authority.

The Python controller validates and snapshots the manifest with the other inputs. It records expected effective checksums separately from session provenance and hands one verified selection to the isolated native runner through the generated request. The native runner rechecks the exact paths and hashes it passes to its current model loaders before timed replay. It treats a mismatch, missing file, or compatibility failure as an unqualified run. A model location or manifest pathname is provenance. Use the four model checksums by role as the semantic model identity.

### Allow declared model differences in a dedicated comparison mode

A model comparison names both bundle manifests and the exact roles expected to change. Making model identity optional in every comparison would admit unplanned weight or build changes. Keep the current code-comparison mode strict and check the separate model comparison against the role checksums and the build.

```yaml
compare:
  model_comparison:
    reference_bundle: models/recorded.yaml
    candidate_bundle: models/yolo-20261207.yaml
    changed_roles: [tracker.yolo_engine]
```

The existing `compare.cases` entries still associate explicit baseline and candidate runs with each case. Resolve the manifests from the YAML and save their checksums and normalized content in the comparison evidence. Match each run's effective model hashes against its side's manifest. The set of model roles actually different between the manifests must exactly equal `changed_roles`. Keep all other semantic comparisons, including the fixture, scoring, algorithm parameters, exact board and runtime, dependencies, CPU policy, workload, timing, and observation mode. Also compare source, runner binary and project library identities across the model cohorts. Model comparison and CPU affinity experiments are separate modes.

An independent round starts with empty tracking state and retains its own completion and integrity evidence. Require three qualified reference and three qualified candidate rounds per case. Use the existing per-case aggregation, with medians, ranges, candidate-minus-reference changes, and explicit optional pass criteria. Report unavailable tracking metrics where a case has no labels or a window has no samples. Do not pool clips or turn an incomplete set into a measured model difference.

## Risks / Trade-offs

- Similar footage can conceal a label offset. Verify both the elapsed presentation time and decoded pixels at the declared offset.
- Slow inference can drop input frames. Keep skipped frames in the visible denominator and retain coverage and placement metrics so the report can show why the score changed.
- A compatible RKNN graph can still contain poor weights. Model load success establishes run readiness. Labeled accuracy and runtime measurements establish the evidence for that case.
- Corrupt gimbal records cannot support formal replay. Use clips that pass the existing fixture checks for board acceptance. The first comparison can use `20261117-1535` for continuous visibility and `20261117-1536` for disappearance and return.

## Migration Plan

Support existing unlabeled configuration, fixture and comparison records through their existing parsing paths. Version new evidence and keep incompatible metric definitions out of the same comparison. Prepare a new scored fixture and run both cohorts using the updated suite. Preserve existing artifacts and baselines. For board acceptance, use the same isolated build and support libraries, the archived settings and gimbal data, and one declared YOLO-only swap. Retain the actual board and environment identities, input and model fingerprints, commands, per-round completion records, and per-case reports.
