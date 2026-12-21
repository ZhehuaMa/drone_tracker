# Spec Delta

## MODIFIED Requirements

### Requirement: Submission cadence and inference search stay unchanged

Detecting SHALL offer every processed frame for detection. Tracking SHALL normally offer frames at the configured interval, with one exception for a pending full-image fallback. Tracking SHALL save the current observation and source data before reading one result and deciding on submission. Replacement MUST NOT add inference workers or wait for arrivals to stop. Each search SHALL follow the single-search rule below.

#### Scenario: Continuous pending replacement
- **WHEN** the current search finishes while newer valid inputs keep arriving
- **THEN** the worker can take the latest pending input without waiting for arrivals to stop

#### Scenario: Tracking reads on an update without submission
- **WHEN** a completed hit is ready between scheduled updates and no fallback is due
- **THEN** Tracking reads and handles it once and records an interval skip without submitting another frame

#### Scenario: Current source observation precedes delayed arbitration
- **WHEN** frame B has a tracking observation and an earlier result A can cause recovery
- **THEN** B retains its own pre-recovery observation and proposed region when submitted before A is evaluated

#### Scenario: Existing early return does not consume output
- **WHEN** invalid input, a duplicate timestamp or repeated tracker jumps cause an existing early return
- **THEN** the update adds no result read or submission and preserves existing cleanup

## ADDED Requirements

### Requirement: Single search per detector frame

Live and Offline YOLO detection SHALL perform at most one inference per searched frame. A normal request SHALL use the available region of interest (ROI), a crop around the expected target, with the existing relaxed confidence threshold. Without an ROI or during fallback it SHALL search the full image at the normal threshold. The detector MUST NOT search tiles or retry the same frame.

#### Scenario: Crop hit
- **WHEN** a normal ROI search finds two qualifying target boxes
- **THEN** the highest scoring target wins and no full-image search is requested

#### Scenario: No usable crop
- **WHEN** acquisition supplies a frame without an ROI and the full image yields no target
- **THEN** one full-image miss is reported without any tile search or fallback

### Requirement: One newer frame after a regional miss

A completed ROI search without a qualifying target SHALL report its own miss and schedule one full-image fallback on the next available newer frame in the same round. The latest eligible queued request at pickup SHALL supply that frame. If none is queued, the tracker SHALL offer the next eligible newer input even between regular submissions. A fallback MUST NOT trigger another fallback or shift the regular schedule.

#### Scenario: Extra opportunity between scheduled updates
- **WHEN** Tracking reads the ROI miss from update 100 at update 101 with interval 4 and no pending input
- **THEN** it offers 101 for full-image detection before handling the saved miss
- **AND** if 101 misses and Tracking continues, 102 and 103 remain ordinary skips and 104 is eligible normally

#### Scenario: Busy worker and replacement
- **WHEN** 104 replaces pending 102 before pickup following an ROI miss on 100
- **THEN** only 104 supplies fallback pixels, timestamp and source data, with no duplicate search for its regular opportunity

#### Scenario: No newer image yet
- **WHEN** 100 misses and only a duplicate of 100 is available before valid 103
- **THEN** the detector waits for newer input and searches the full image of 103 once

#### Scenario: Round ends before pickup
- **WHEN** tracking stops after a crop miss before a newer frame is taken
- **THEN** the next round starts without any inherited fallback

### Requirement: Tracking interval default and overrides

Live and Offline Tracking SHALL default to one normal submission opportunity every 4 processed tracker updates. Both SHALL honor an explicit valid `tracker.yolo_interval` in units of processed updates.

#### Scenario: Default in both modes
- **WHEN** either mode runs uninterrupted Tracking without an override or crop miss
- **THEN** normal opportunities occur at counts 4, 8 and 12

#### Scenario: Explicit shorter interval
- **WHEN** either mode sets `tracker.yolo_interval` to 2 and a crop miss at 4 requires fallback at 5
- **THEN** update 5 supplies the extra opportunity and ordinary opportunities continue at 6 and 8
