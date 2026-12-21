# Design

## Context

Repeated searches can hold the detector on an old image while newer frames arrive. After a crop misses, move the wider search to fresher input. See [the proposal](proposal.md) for motivation.

At RK3576 base `ef52d2ffec38db62738cb3b20e2aec1bf159962b`, `src/hybrid_tracker/yolo_detector.cpp:307` starts a sequence of crop, full-image and overlapping tile searches. The current arbitration requirement explicitly preserves that sequence. The [delta](specs/detection-tracking-arbitration/spec.md) supersedes that clause and qualifies the interval skip while keeping its existing requirement heading for synchronization.

## Goals / Non-Goals

Keep one worker, one replaceable waiting request and protected unread results. Preserve the tracker’s decisions about accepting detections, counting misses and recovering from loss. Exclude immediate template reset, model changes, new parameters and changes to Offline playback timing.

## Decisions

### Select one search at worker pickup

Use the normal region of interest (ROI), a crop based on the prediction or displayed box, with the current relaxed threshold. Use the normal threshold on full images. Preserve target class filtering and highest-score selection. Retrying the same frame or scanning tiles prolongs work on stale pixels. A crop miss now reaches the tracker as a separate negative result, so existing loss counting can advance sooner.

### Keep fallback state with the detector

The tracker thread supplies complete requests. The detector worker alone reads the selected image through its preprocessing session and runs the synchronous device call. Protect pending fallback and its missed source identity with the existing detector lock. An instruction attached only to a waiting request could disappear on replacement. Keeping it until pickup allows newer eligible work to replace that request without retaining the missed image.

1. The worker finishes a successful ROI execution on frame 100 with no target. Publish that result and mark one fallback together. Keep preparation and execution errors distinct from completed misses.
2. On update 101 the tracker records its observation, takes one result and decides whether to submit before evaluating that result. If no newer request is waiting and fallback remains due, offer 101 even off interval. Keep the opportunity pending through invalid input or rejection. Preserve unread-result protection and never read twice.
3. At pickup consume the fallback once for a strictly newer source in the same round. If 104 replaced 102 before pickup, use all of 104’s data and override only the search area. Never run an extra search when a regular opportunity coincides.
4. Resume the original update count. A fallback on 101 leaves 104 due. Full-image misses cannot extend the sequence. Acquisition still offers each processed frame.
5. On round end or stop cancel waiting work, drain active image access and clear pending state before reuse. Prevent late completions from restoring old state. Keep device buffers alive until synchronous access ends.

### Retain the interval of 4

The ROS parameter declaration in `src/drone_tracker_node.h:175` and tracker default in `src/hybrid_tracker/hybrid_tracker.h:25` agree. Live and Offline share parameter loading and tracker creation in `src/drone_tracker_node.cpp:1132–1189`. The production camera and shared video templates specify 4. Preserve overrides such as 3 in `parameters/balloon_tracker_params.yaml`. No launch override is needed. Switching to 2 would also shorten the no-result timeout because its strict threshold is three times the interval times the loss limit. With limit 5, timeout occurs on update 61 versus 31 without results.

### Evidence for the choice

The retained reports are `/data/projects/nickluo/offline-compare-20261221/comparison.md` and `/data/projects/nickluo/offline-interval2-20261221/comparison.md`. Each ran five serial rounds on Firefly ROC-RK3576-PC-EXT `66d951ffcdd3c337`. Round 3 used YOLO-only revision `58433700c82cff1104f6c004c6a7da7788197464` and `balloon_yolov8n_indoor_finetune_20261210_mixed_int8_fp16.rknn`. Each round replayed the six 20261117 clips ending 1535, 1536, 1547, 1613, 1613-01 and 1636.

| Build and interval | Publication p95 | Coverage | False tracks | Skipped | Success at IoU ≥ 0.50 |
|---|---:|---:|---:|---:|---:|
| Base 4 | 15.56 ms | 92.80% | 406 | 272 | 67.18% |
| YOLO only 4 | 14.96 ms | 92.32% | 77 | 195 | 69.02% |
| YOLO only 2 | 30.69 ms | 90.43% | 91 | 286 | 69.24% |

Coverage counts valid boxes on 5,442 visible frames. Intersection over union (IoU) divides box intersection area by union area. Success requires at least half overlap by that measure across all visible frames, including skips and invalid boxes as misses. False tracks count boxes on 803 absent frames.

The 95th percentile (p95) runs from scheduled frame time to return of the ROS `/fpv/target_bbox` publication call, including queue delay. It excludes subscriber delivery. Matched publications include invalid boxes. Skipped frames among the 6,245 scheduled have no timing sample. These Offline measurements cannot establish live camera latency or isolated model speed.

Interval 4 favors coverage and responsiveness. Interval 2 gained 0.22 percentage points at IoU ≥ 0.50 and 3.93 at 0.75. Each YOLO-only setting ran once. Repeated combined builds at 4 varied by 2.33 points at 0.50, exceeding the observed 1.84-point improvement over base. This illustrates variability without measuring YOLO-only repeatability.

## Risks / Trade-offs

- Lost small targets → Review clip 1547, where coverage fell from 95.71% to 86.39% against base at 4. Report per-clip results because 1636 contributed 240 of 286 skips at 2.
- Misleading diagnostics → Preserve historical tile decoding for recorded traces. Emit only actual crop or full-image stages in new runs, consistent with the active diagnostic change’s requirement to distinguish executed stages.

## Migration Plan

1. After approval, adapt the YOLO-only source and test changes selectively. Exclude experimental planning files.
2. Run deterministic checks, then compare serial Offline replays and verify live tracking separately before rollout.
3. If regressions warrant rollback, restore the previous tracker release with the same models and parameter overrides. No configuration migration is required.
