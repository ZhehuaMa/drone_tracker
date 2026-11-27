# Proposal

## Why

An outdoor readability check needs the live scene and a visible test box on the same screen even when there is nothing for the tracker to detect. The existing HDMI probe displays a test box over a generated pattern, so it cannot show how the box looks against the actual scene.

## What Changes

- Add `--camera <camera.yaml>` to camera-capable builds of `osd_hdmi_probe`. Use the camera settings from the deployed tracker configuration and draw one moving green test box with the existing on-screen display (OSD).
- Keep the generated pattern as the default. For example, `osd_hdmi_probe 120 1` continues to show the pattern for two minutes. Adding `--camera /opt/drone_tracker/config/camera.yaml` displays live video for the same timed check.
- Keep the test box local to the display. The probe runs independently of the tracker service and its telemetry, models, and recording.
- Report camera configuration and capture failures explicitly. Release any devices acquired by the probe on completion or failure.

## Capabilities

### New Capabilities

### Modified Capabilities

- `rk3576-hdmi-osd` gains an opt-in live-camera input for the independent HDMI probe.

## Impact

The change affects the RK3576 HDMI probe, its build wiring, and the HDMI operation guide. The HDMI-only standalone build continues to provide the generated-pattern probe. The deployed tracker configuration serves as read-only input to the probe.
