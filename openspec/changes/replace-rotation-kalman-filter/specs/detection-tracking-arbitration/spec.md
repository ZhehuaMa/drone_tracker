# Spec Delta

## ADDED Requirements

### Requirement: Box prediction uses accepted image measurements

The tracker SHALL predict the center at capture time using the accepted image position and pixel velocity. It SHALL hold the last accepted width and height until a new box is accepted. The resulting rectangle SHALL use top-left coordinates for search and comparisons. Camera orientation SHALL have no effect on the prediction.

#### Scenario: Construct a search box from the predicted center

- **WHEN** the predicted center is (320, 240) and the last accepted size is (80, 40) pixels
- **THEN** the prediction used by search and comparison has top-left (280, 220) and size (80, 40)

#### Scenario: Brief missed update with a valid prediction

- **WHEN** an active track misses one measurement and remains eligible to produce a box
- **THEN** the box center is projected to the missed frame's capture time and the accepted width and height are retained

#### Scenario: Gimbal input changes while the images stay the same

- **WHEN** two otherwise identical runs receive different gimbal orientations
- **THEN** their tracking predictions and search decisions are identical

### Requirement: Both DCF modes use the accepted motion state

With DCF disabled, the tracker SHALL use center smoothing and retain the configured divergence reset. With DCF enabled, the optional image-based center tracker SHALL retain its fusion and fallback behavior. In both modes, jump checks SHALL use the prediction from before the candidate measurement. A rejected candidate SHALL leave the accepted motion and size unchanged.

#### Scenario: A one-frame jump is rejected in either mode

- **WHEN** a NanoTrack or DCF-fused candidate exceeds the jump criteria against both references
- **THEN** the jump follows the existing rejection rules and a later prediction is still based on the preceding accepted state

#### Scenario: DCF falls back to a valid NanoTrack center

- **WHEN** DCF is enabled, its center fails confidence or divergence checks, and NanoTrack supplies a box that passes arbitration
- **THEN** the tracker uses that NanoTrack box and its center contributes to subsequent predictions

### Requirement: Recovery re-anchors the motion estimate

On successful YOLO initialization or recovery, the tracker SHALL establish a new motion estimate from the detection's source box and any successful catch-up measurements in capture order. Failed recovery SHALL NOT make partial results available as a successful re-anchor. The next round SHALL begin with no prediction or accepted size.

#### Scenario: Delayed detection starts a new track

- **WHEN** YOLO initializes on frame 100 and tracking catches up with accepted measurements through frame 103
- **THEN** subsequent predictions use the recovered trajectory, and the last accepted catch-up box supplies the size

#### Scenario: Recovery image is absent

- **WHEN** a delayed result retains comparison boxes but its source image has been evicted
- **THEN** comparisons still use the saved source prediction and the result cannot establish a new motion estimate
