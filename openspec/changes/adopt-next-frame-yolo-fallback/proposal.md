# Proposal

## Why

Repeated searches on an old image can delay updates while a moving target leaves the search area. Six recorded clips on Firefly RK3576 showed fewer false tracks and skipped frames when the detector moved on to newer images, with a small loss of visible target coverage.

## What Changes

- In live and Offline tracking, run the YOLO object detector once per searched frame. Use the region of interest (ROI), the crop around the predicted target, when available. Otherwise search the full image. Remove tiled searches over overlapping image sections.
- Report an ROI miss immediately and reserve one full-image search for the next available newer frame. Today a miss on frame 100 can trigger full-image and tiled searches on 100. With this change, if 101 is next available, search its full image once and keep the normal tracking opportunity at 104.
- Retain the default `tracker.yolo_interval` of 4 processed updates and respect explicit settings. Keep acquisition eligible on every update. Exclude the experiment that immediately resets the tracking template.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `detection-tracking-arbitration` currently requires the same-frame search sequence. Replace that obligation and define the single extra submission opportunity following a crop miss.

## Impact

The shared HybridTracker scheduler and asynchronous YOLO worker change together. Update detector tests, stage diagnostics documentation and standalone detector guidance. Keep the existing model interfaces, ROS messages, parameter files and tracking loss rules. Review per-clip misses alongside timing before rollout.
