# rk3576-camera-focus-viewer Specification

## Purpose

Provide a saved host command for viewing a connected RK3576 camera while manually adjusting lens focus, with temporary tracker suspension and recoverable session cleanup.

## Requirements

### Requirement: Device selection and preflight
The launcher SHALL select a sole ready ADB device or accept an explicit serial. It SHALL reject missing dependencies, ambiguous selection, non-root access, or unsupported board and camera topology before pausing the tracker.

#### Scenario: Multiple ready boards
- **WHEN** two ready devices are connected and no serial is supplied
- **THEN** the command fails with instructions to supply a serial and neither tracker is stopped

#### Scenario: Unsupported camera
- **WHEN** the selected board does not expose the supported SC233HGS topology
- **THEN** the command fails before stopping the tracker

### Requirement: Native focus preview
The launcher SHALL upload its bundled helper each run. It SHALL verify 30 decoded 1920×1200 frames before opening FFplay through ADB forwarding. The preview SHALL use the existing 60 fps, 24 Mbps H.264 pipeline without a scaling stage.

#### Scenario: Board reboot
- **WHEN** a supported board has lost its previous temporary helper after reboot
- **THEN** a new launcher invocation uploads a fresh helper and can start preview

### Requirement: Session resource cleanup
Closing the viewer, interrupting the launcher, or losing host heartbeats SHALL stop the owned capture process. Cleanup SHALL restore the tracker only if it was running before the session. The host SHALL remove only the forwarding entry it created. Startup and cleanup failures SHALL produce nonzero status and identify retained logs.

#### Scenario: Running tracker and failed preview
- **WHEN** the tracker was active and encoder startup fails after it is stopped
- **THEN** cleanup attempts tracker restoration and the command exits nonzero

#### Scenario: Initially inactive tracker
- **WHEN** the tracker was inactive and the viewing session ends
- **THEN** cleanup leaves the tracker inactive

#### Scenario: Occupied host port
- **WHEN** another process already owns the requested forwarding port
- **THEN** startup fails without replacing or removing that forwarding entry

### Requirement: Manual operation documentation
The repository SHALL document the executable command, host and board dependencies, optional serial selection, temporary service effects, log location, and recovery after disconnection. It SHALL describe the viewer as a focus aid rather than numerical lens calibration.

#### Scenario: Manual launch
- **WHEN** a user follows the documented command from the repository root
- **THEN** no edits to machine paths, device serials, or historical helper paths are required
