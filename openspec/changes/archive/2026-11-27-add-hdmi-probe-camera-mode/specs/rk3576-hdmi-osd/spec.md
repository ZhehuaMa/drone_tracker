# Spec Delta

## ADDED Requirements

### Requirement: HDMI probe defaults to the generated input

The HDMI probe shows a test image on the connected display. Without `--camera`, it SHALL use the existing generated input. This mode SHALL leave camera devices unopened.

#### Scenario: Run the original two-argument command

- **WHEN** an operator runs `osd_hdmi_probe 120 1`
- **THEN** the probe runs one 120-second generated-input window and shows the existing moving test box
- **AND** no camera device is opened

#### Scenario: Run with no arguments

- **WHEN** an operator runs `osd_hdmi_probe` without arguments
- **THEN** the probe uses three seconds and two openings as its defaults

### Requirement: HDMI probe can display a local test box on live camera video

A camera-capable probe SHALL accept `--camera <camera.yaml>` to select live input. It SHALL read the camera settings from the supplied deployed tracker configuration. With live input, the existing on-screen display (OSD) SHALL draw a single moving green test box over the camera video.

#### Scenario: Display live input using the production configuration

- **WHEN** the operator runs `osd_hdmi_probe 120 1 --camera /opt/drone_tracker/config/camera.yaml` on an RK3576 board with the devices available
- **THEN** the probe shows the configured camera's live video with one moving green test box for a 120-second window starting with the first usable frame

### Requirement: The probe test box stays local to HDMI

In camera mode, the probe SHALL use its test box only for HDMI display. It MUST NOT run detection or tracking models, publish target observations, subscribe to live telemetry, or start a recording.

#### Scenario: The deployed configuration enables recording

- **WHEN** the probe reads a valid deployed camera configuration with recording enabled
- **THEN** the probe displays live video and the local box without starting recording or publishing messages
- **AND** telemetry fields use the existing unknown-value display

### Requirement: Camera-enabled probe failures are explicit

The probe SHALL exit nonzero with a diagnostic when camera mode is unavailable, the requested configuration is invalid, or the configured source fails. It MUST NOT fall back to the generated input after an explicit camera request.

#### Scenario: The camera configuration path is missing

- **WHEN** the operator supplies `--camera /nonexistent/camera.yaml` to a camera-capable build
- **THEN** the probe reports invalid camera configuration and exits nonzero before opening camera or display devices

#### Scenario: The build contains only the generated-input probe

- **WHEN** the operator supplies `--camera <camera.yaml>` to the HDMI-only standalone build
- **THEN** the probe reports that camera support is unavailable in that build and exits nonzero

#### Scenario: Camera startup fails after HDMI is acquired

- **WHEN** the probe owns HDMI and the configured camera fails to open
- **THEN** the probe reports the camera failure and exits nonzero
- **AND** it releases the HDMI device

### Requirement: Camera probe releases resources between openings

The probe SHALL release its camera and display resources on normal completion, handled interruption, and startup or runtime failure. A timed camera window SHALL count toward a successful run only if it displayed camera frames.

#### Scenario: Run two live-camera windows

- **WHEN** the operator runs `osd_hdmi_probe 5 2 --camera /opt/drone_tracker/config/camera.yaml` on the production board
- **THEN** both openings display live video independently
- **AND** the probe releases both devices after the last opening so the tracker service can open them again

#### Scenario: Interrupt the live-camera probe

- **WHEN** the operator interrupts the probe while it is showing live camera frames
- **THEN** the probe stops and releases both devices
