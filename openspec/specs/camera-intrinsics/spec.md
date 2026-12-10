# camera-intrinsics Specification

## Purpose

Give ROS tracking consistent camera geometry across platforms and lens changes. Camera intrinsics convert image pixels into camera directions; effective values must describe the pixels delivered to tracking and remain reproducible in recorded evidence.

## Requirements

### Requirement: Focal overrides take precedence independently

Both ROS platforms SHALL use a supplied finite positive `camera.fx` or `camera.fy` directly in delivered-image pixels. Each omitted axis SHALL be calculated independently. The system MUST distinguish absence from an explicitly supplied invalid value. Explicit zero, negative, NaN, infinity, or wrong-type overrides SHALL fail startup with the parameter name.

#### Scenario: One calibrated axis
- **WHEN** `camera.fx=900`, `camera.fy` is omitted, the lens is 4 mm, pixels are 3 micrometers, reference size is 1920 by 1200, and delivered size is 960 by 300
- **THEN** `fx=900` is unchanged and `fy` is approximately `333.3333333333333`

#### Scenario: Invalid override is not absence
- **WHEN** an explicit `camera.fx=.nan` is supplied with otherwise valid physical inputs
- **THEN** startup fails naming `camera.fx` instead of calculating a replacement

### Requirement: Physical focal calculation uses delivered dimensions

For a missing focal axis, the system SHALL calculate `base = focal_length_mm * 1000 / pixel_size_um`. It SHALL calculate `fx = base * delivered_width / reference_width` or `fy = base * delivered_height / reference_height`. Reference dimensions SHALL be `mv_camera.width_px/height_px`. Delivered dimensions SHALL come from the input source. HDMI dimensions MUST NOT affect this calculation.

#### Scenario: Lens replacement at native resolution
- **WHEN** the lens changes from 4 mm to 8 mm, pixels remain 3 micrometers, native input remains 1920 by 1200, and both overrides are omitted
- **THEN** after restart both focal values change from approximately `1333.3333333333333` to `2666.6666666666665`

#### Scenario: Unequal resize ratios
- **WHEN** the lens is 4 mm, pixels are 3 micrometers, reference size is 1920 by 1200, and delivered size is 960 by 300
- **THEN** calculated `fx` is approximately `666.6666666666666` and `fy` is approximately `333.3333333333333`

### Requirement: Calculation inputs fail clearly when unusable

Delivered dimensions SHALL be positive. A failed image-size query SHALL fail startup. Physical values used for calculation SHALL be finite and positive. Reference dimensions used for calculation SHALL be positive. A calculated focal value SHALL be finite and positive. Invalid input or result SHALL fail startup with a specific diagnostic. Unused physical fields MUST NOT invalidate two valid focal overrides.

#### Scenario: Missing physical input
- **WHEN** `camera.fy` is omitted and `mv_camera.pixel_size_um=0`
- **THEN** startup fails naming `mv_camera.pixel_size_um`

#### Scenario: Overrides avoid physical calculation
- **WHEN** both focal overrides are valid and the unused lens or reference fields contain placeholders
- **THEN** focal resolution accepts the overrides and still validates delivered dimensions

### Requirement: ROS video derivation describes the recording camera

For a ROS video input with either focal override omitted, the physical lens, pixel size, and reference dimensions SHALL be explicitly provided for the camera that recorded that video. The system MUST NOT silently derive video intrinsics from unrelated parameter defaults. Existing Jetson configurations with explicit physical inputs SHALL remain supported.

#### Scenario: Video without camera identity
- **WHEN** a video supplies neither focal overrides nor explicit recording-camera physical inputs
- **THEN** startup identifies the missing physical parameters instead of using camera defaults

### Requirement: ROS image center always comes from delivered resolution

Both ROS platforms SHALL calculate `cx = delivered_width / 2.0` and `cy = delivered_height / 2.0`. They MUST NOT use nominal sensor, requested output, or HDMI dimensions for the center. The ROS node SHALL reject legacy `camera.cx/cy` inputs with an instruction to remove them. Standalone replay SHALL retain its explicit four-intrinsic format.

#### Scenario: Odd delivered dimensions
- **WHEN** the input source reports 641 by 481 pixels
- **THEN** the resolved center is `(320.5, 240.5)`

#### Scenario: Legacy center parameter
- **WHEN** a ROS configuration supplies `camera.cx=960`
- **THEN** startup explains that `camera.cx` must be removed because the center is calculated

### Requirement: Effective calibration metadata is reproducible

Recording identity and enabled diagnostic identity SHALL include finite resolved `camera.fx/fy/cx/cy`. Each focal value SHALL identify its source as supplied or calculated. Calculated values SHALL retain their lens, pixel-size, reference-size, and delivered-size inputs. Recording focal values SHALL remain numeric for regression preparation. Configured missing-value placeholders MUST NOT replace effective values.

#### Scenario: Automatically derived camera recording
- **WHEN** a native 1920 by 1200 camera records with a 4 mm lens, 3 micrometer pixels, and no focal overrides
- **THEN** its identity contains numeric `fx/fy` near `1333.3333333333333`, center `(960,600)`, and calculated provenance
- **THEN** regression preparation accepts the effective focal values

### Requirement: ROS templates default to physical derivation

The three RK3576 ROS templates SHALL comment out focal overrides and remove explicit center entries. The video template SHALL expose physical-input placeholders that must be filled for derivation. Comments and documentation SHALL explain units, reference dimensions, overrides, and restart requirements. Standalone replay templates and historical evidence MUST remain unchanged.

#### Scenario: Camera template without focal overrides
- **WHEN** a camera template retains its valid physical-camera values and users provide the required device and model configuration
- **THEN** omitted focal overrides resolve without requiring four manually entered intrinsics

### Requirement: Calibration remains fixed after startup

Both ROS platforms SHALL resolve calibration before starting capture or tracking. Runtime changes to focal overrides and physical geometry inputs SHALL be rejected with an instruction to restart. Prediction and RK3576 line-of-sight output SHALL use the same resolved focal values and calculated center throughout a node lifetime.

#### Scenario: Runtime lens update
- **WHEN** an initialized node receives a change to `mv_camera.focal_length_mm`
- **THEN** the update fails and explains that applying the lens change requires a restart
