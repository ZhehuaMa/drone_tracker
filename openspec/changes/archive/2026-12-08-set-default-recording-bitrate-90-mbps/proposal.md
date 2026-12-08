# Proposal

## Why

The current 12 Mbps default gives the camera recorder a smaller video data budget than operators want for footage with motion. Make the operator-selected 90 Mbps target the default so new configurations get that budget without an extra startup override.

## What Changes

- Set the startup target `recording.bitrate_bps`, expressed in bits per second, to `90000000` (90 Mbps) in the application and in camera templates that specify it.
- Keep accepting explicit startup targets. An existing configuration that specifies `12000000` continues to request 12 Mbps.
- Update operator guidance and the existing recording configuration regression. Preserve 12 Mbps as the explicit setting used for the original five-minute acceptance run.

## Capabilities

### New Capabilities

### Modified Capabilities

- `rk3576-camera-recording` changes the default encoding target and identifies the historical 12 Mbps acceptance setting explicitly.

## Impact

This affects the recording startup configuration, the SC233HGS and AR0234 camera templates, the recording guide, and the RK3576 ROS regression. The AR0234 template still disables independent recording. At the new target, 90 Mbps corresponds to approximately 40.5 GB per hour before container overhead and variation in actual output.
