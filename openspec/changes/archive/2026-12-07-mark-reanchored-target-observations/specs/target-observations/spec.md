# Spec Delta

## ADDED Requirements

### Requirement: Re-anchor marker has a one-valid-box lifetime

RK3576 SHALL use `Detection2D.id` on `/fpv/target_bbox` as a transient re-anchor event field. A successful tracker initialization or re-anchor SHALL mark the first valid target observation that the tracker publishes afterward with `id = "reanchored"`. An ordinary valid target observation SHALL use `id = ""`. The marker SHALL be consumed by one valid target observation.

#### Scenario: Successful initialization marks its first box

- **WHEN** the tracker successfully initializes from a detector observation and publishes its first valid box afterward
- **THEN** that box has `id = "reanchored"`

#### Scenario: Successful pull-back marks only its first box

- **WHEN** a successful YOLO re-anchor publishes a valid box at a unique reference time and the next valid tracking observation follows
- **THEN** the re-anchored box has `id = "reanchored"` and the next ordinary tracking box has `id = ""`

### Requirement: Invalid observations do not carry a re-anchor marker

Invalid and no-target observations on `/fpv/target_bbox` SHALL use `id = ""`. They SHALL preserve the existing invalid-observation rule of using an empty `frame_id`. An invalid observation MUST NOT consume a pending re-anchor marker.

#### Scenario: No-target observation after pending re-anchor

- **WHEN** a re-anchor marker is pending and an invalid or no-target observation is published before the next valid target observation
- **THEN** the invalid observation has empty `frame_id` and empty `id`
- **THEN** the next valid target observation has `id = "reanchored"`

### Requirement: Duplicate suppression preserves the next re-anchor marker

If a successful re-anchor occurs at a reference time that is not strictly newer than the last published observation, the system SHALL suppress that observation pair and preserve the pending re-anchor marker. The next valid target observation SHALL be marked `id = "reanchored"`. A new tracking round SHALL clear any pending marker.

#### Scenario: Re-anchor lands on a repeated observation time

- **WHEN** a successful re-anchor uses a reference time already used by a published observation
- **THEN** that box-and-LOS pair is not published
- **WHEN** the next valid target observation uses a strictly increasing time
- **THEN** that observation is marked `id = "reanchored"` and its LOS angular rates start from zero

### Requirement: The re-anchor marker does not alter LOS publication

`/fpv/target_los` SHALL remain a `geometry_msgs/msg/TwistStamped` observation paired by timestamp with `/fpv/target_bbox`. The LOS topic SHALL NOT gain a re-anchor marker field. Existing LOS validity and rate-reset behavior SHALL remain unchanged.

#### Scenario: Marked box publishes with valid LOS

- **WHEN** a marked target box is published with a valid camera orientation
- **THEN** the paired LOS message keeps type `geometry_msgs/msg/TwistStamped`, timestamp `camera_flu` validity, and the existing LOS fields
- **THEN** the LOS message has no re-anchor marker field and its angular rates follow the existing rate-reset rule
