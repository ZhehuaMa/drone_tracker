# Evaluate one saved Offline execution

[Documentation index](../README.md) · [Runner operations](../operations/RK3576_OFFLINE.md)

The installed `rk3576_offline_evaluate` calculates metrics from one saved run.
It does not load models, replay the pipeline, import ROS, or require NPU access.
It has no baseline, cohort, candidate/reference, comparison, or cross-run verdict.

```bash
rk3576_offline_evaluate RUN --output NEW_EVALUATION
rk3576_offline_evaluate RUN --output NEW_EVALUATION --analysis analysis.yaml
```

The input run remains read-only. The destination must be new and outside the run.
Version-one runner records and version-two raw diagnostic events are supported.
Checksums, raw-record CRCs, producer sequences, synchronized endings, exact event
pairs, source identities, and closed output bag counts are verified first.
Incomplete evidence remains visible; affected authoritative metrics are unavailable.
Exit 0 indicates complete evidence, 1 indicates incomplete evidence, and 2 indicates
invalid arguments, settings, or unsupported/unreadable record formats.

## Analysis settings and labels

Optional settings accept only `labels`, `source_sha256`, `target_label`, and named
`windows`. JSON works with standard Python; YAML additionally requires PyYAML.
Window boundaries are integer nanoseconds relative to playback zero. Each window
uses `[start,end)`. The required `full` window always covers the complete clip.

```yaml
labels: labels.jsonl
source_sha256: REPLACE_WITH_SAVED_VIDEO_SHA256
target_label: balloon
windows:
  inspection:
    start_ns: 1000000000
    end_ns: 2000000000
```

Each label row supplies ordered zero-based `frame_index`, source-relative
`timestamp_seconds`, and `ground_truth`. An empty array means explicit absence.
A present entry has `label` and `bbox_xyxy_inclusive`. The evaluator verifies the
source checksum, frame inventory/times, dimensions, target, and geometry. Exported
decimal times may round by at most 0.5 ms; the verified source map supplies the
exact time once. Inclusive `[x1,y1,x2,y2]` becomes continuous
`[x1,y1,x2+1,y2+1]`, so a one-pixel annotation has area one.

## Metric populations and clocks

Every metric retains its version, unit, window, sample count, availability, and
unavailable reason. Ratios also retain numerator and denominator. Duration
summaries include mean/min/max/P50/P95/P99 with nearest-rank percentiles.
An empty denominator, zero observed events, unavailable evidence, and unsupported
label support remain distinct. Update throughput is call starts per elapsed
window second. A call starting inside a window retains its complete duration even
when it finishes after the window. Nested initialization/catch-up work is not
added again to update duration.

Operational families include publication counts/validity, invalid spans, gaps,
initial no-output duration, observation suppression,
update/detector/inference timing, request acceptance/rejection/replacement and
queue waits, actual clear reasons/recovery, initialization/catch-up outcomes,
preparation memory/cache cost, supply lateness, and complete frame dispositions.
OFF notifications are counted separately from frame publications, accuracy,
publication gaps, and throughput. Unrecovered clears retain observed lower bounds.
An unrecovered bound ends at its round's recorded stop or the analysis-window end,
whichever comes first. Its ending reason and window truncation remain explicit.
Catch-up phase duration is the exact same-update `InitializeEnd` to `CatchupEnd`
interval. Initialization with no follow-up frames is not a catch-up attempt.
Catch-up phases and individual steps belong to windows by their start time and
retain their full durations when they finish after a window ends.

Latency ends at each successful topic publication completion P. With source offset
r, actual supply A, observation reference R, saved monotonic origin M0, and system
origin E0:

| Metric | Formula |
|---|---|
| `frame_age_at_publish_ms` | `(P - (M0 + r)) / 1e6` |
| `input_supply_to_publish_ms` | `(P - A) / 1e6` |
| `prediction_lag_at_publish_ms` | `(P - (M0 + R - E0)) / 1e6` |

For source 1.000 s, supply 1.010 s, reference 1.020 s, and bbox completion 1.080 s,
these are 80, 70, and 60 ms. In the standalone protocol, R is the frame capture
time rather than a pose-selected reference.
Subscriber receipt and bag-write time are never latency endpoints. Exact source,
update, request, round and observation identities join the evidence; publication
time never selects a source frame or label.
The integrity reader also reconciles each captured target-box attempt with its raw
diagnostic start, end, outcome, and source identity. A contradictory call result,
missing attempt, or missing/duplicate timed frame supply makes metrics unavailable.

## Capture-time and predicted accuracy

Capture-time rows retain every active source frame. Known skips, suppression,
invalid boxes, misplaced boxes, missing evidence, and inactive intervals stay
distinct. IoU means intersection area divided by union area. At both inclusive
cutoffs 0.50 and 0.75, visible-frame success includes known misses. Placement
success uses only valid boxes on visible frames. Coverage uses all visible frames.
For 100 visible frames, 80 valid boxes, and 60 hits: coverage is 80%, placement
success is 75%, and visible-frame success is 60%. False-track rate uses absent
frames; no absent frames gives an unavailable empty denominator. Source-time
acquisition, reacquisition after absence, and visible miss intervals preserve
unrecovered/truncated endings and restart for each tracking round.
Full source-time visibility segments end at an OFF or new-round boundary before
analysis windows are applied. Window clipping retains the original onset and
acquisition/reacquisition kind, including boundaries that fall between frames.

A selected frame can finish an update without being consumed, for example when
the production tracker clears an implausible box jump. A matching `UpdateEnd`
and `PublishSkipped` with reason `NotConsumed` establish the
`selected_not_consumed` outcome. The exact run, round, update, and source-frame
identities must agree, and the update must finish before the skip event. This is
a known nonpublication, separate from a frame discarded by the latest-frame
consumer. A visible frame in this category remains a miss. An unmatched skip
event remains missing evidence; it cannot make accuracy available.

Predictions are scored at their declared reference time after reversing the saved
clock mapping. Their scorable observation population is separate from all-frame
capture-time success. Later-reference boxes cannot reconstruct missing
capture-time geometry. No skipped output, validity flag, or prediction is invented.
`predicted_observations.center_error_px` summarizes center distance in pixels for
valid predicted boxes with scorable visible labels. Its sample count excludes
invalid boxes, absent targets, and unresolved label support.

Interpolation policy 1 linearly interpolates all four continuous edges between
adjacent valid labels. For reference t between t0 and t1, weight is
`a=(t-t0)/(t1-t0)` and each edge is `(1-a)*edge0+a*edge1`. Width and height change too:

| Time | Continuous edges | Width | Height |
|---|---|---:|---:|
| 1.000 s | [100,50,140,90] | 40 | 40 |
| 1.020 s | [110,55,160,115] | 50 | 60 |
| 1.040 s | [120,60,180,140] | 60 | 80 |

Exact times use exact labels. Two absent endpoints imply absence between them.
Mixed visibility, missing adjacent rows, known cuts, identity changes, dimension
changes, and references outside the label range are unscorable. Extrapolation and
holding a nearest box are prohibited. Each observation retains its reference,
bounding label IDs/times, interval, weight, geometry, policy version, and exact,
interpolated, absent, or unresolved classification. Reports count all observations
and expose interpolation coverage. Linear edge motion is an analysis assumption.

Each evaluation writes deterministic `analysis.json`, `integrity.json`,
`metrics.json`, `frames.csv`, `observations.csv`, and an English `report.md`.
The analysis identity records evaluator-source checksums, settings, execution
identity and label identity. Repeating analysis uses a new destination and leaves
the run and previous reports unchanged.
