# Tasks

## 1. Probe implementation and usage

- [x] 1.1 Enable opt-in capture in `src/platform/rk3576/osd/hdmi_probe.cpp` and its CMake target. Accept `--camera <camera.yaml>` in the full RK3576 test build and retain both legacy positionals and their defaults. Verify that the full build links the camera sources without linking the RKNN runtime and that the HDMI-only standalone build preserves the generated-input target.
- [x] 1.2 Show live camera frames with the existing single test box in the probe. Reuse the configured camera source and preserve its frame timestamps. Confirm by code inspection and integration checks that camera mode only submits the box to HDMI, times the window from its first usable frame, and cleans up both devices on exit or failure.
- [x] 1.3 Cover the command and input boundaries with focused checks. Exercise missing or invalid camera configuration before HDMI access, the generated default, and the unavailable-camera diagnostic in the standalone build. Run the relevant existing OSD renderer and presenter tests to check box placement and display lifecycle.
- [x] 1.4 Explain operator usage in `docs/operations/RK3576_HDMI_OSD.md`. Verify that the examples match the command interface, configuration scope, device ownership, and available build variants.

## 2. Board integration

- [x] 2.1 Exercise the generated mode, camera mode with two openings, camera-mode interruption, and camera startup failure on the production RK3576 board. Check for displayed frames in each successful opening, camera inactivity in generated mode, and release of camera and display devices on exit. Restore the tracker service to its prior state and confirm that it can reopen both devices. Record the source and binary identity, board environment, device and input identities, commands and exit statuses under this change. Follow the repository's deployment and system RKNN evidence instructions. Record direct screen observations separately from counters and identify any checks not performed.
