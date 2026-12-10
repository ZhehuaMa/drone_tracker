# Proposal

## Why

The working camera focus viewer currently lives in temporary, board-specific files outside the repository. Users need a saved command they can run after connecting a different board or rebooting it.

## What Changes

- Save the existing SC233HGS preview pipeline and its host launcher in `scripts/`.
- Select the sole ready ADB device automatically, or accept an explicit serial number.
- Discover host executables through `PATH`, upload the helper each session, and keep diagnostic logs.
- Preserve temporary tracker suspension and automatic restoration when the viewer ends.
- Document dependencies, the launch command, and recovery limits.

For example, connecting one board and running `./scripts/camera_focus_viewer.py` will upload the helper, pause its running tracker, and open the live view. Closing the view will release the camera and restore the tracker.

## Capabilities

### New Capabilities

- `rk3576-camera-focus-viewer`: Manual camera focus preview through ADB, including device selection and session cleanup.

### Modified Capabilities

None. Tracking algorithms, ROS interfaces, installed configuration, and production binaries retain their current behavior.

## Impact

Adds a Python standard-library host launcher and a Bash board helper. The host needs `adb`, `ffmpeg`, and `ffplay`. The board uses its existing V4L2 camera tools, GStreamer hardware encoder, and systemd service manager. This is the user-requested persistence of the already authorized viewing workflow; it does not change tracker semantics or permanent service configuration.
