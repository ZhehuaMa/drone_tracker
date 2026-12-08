# Design

## Context

A configuration that leaves the camera recording bitrate unspecified currently requests 12 Mbps. The update gives it the operator-selected 90 Mbps target. The node reads `recording.bitrate_bps` at startup and forwards it to the recording worker. An explicit value in a camera parameter file takes precedence over the application default.

## Goals / Non-Goals

- Keep the startup parameter, the camera configuration passed to the worker, and both explicit camera templates consistent.
- Retain the existing recording enablement rules and encoder rate validation. The encoder still decides which explicit targets it accepts.
- Limit the change to the default target and its documentation and tests. Camera capture, tracking, the hardware encoder settings other than the default target, and storage protection already have separate contracts.

## Decisions

- Use a shared C++ default for the ROS startup parameter and `CameraRecordingConfig`, which carries the value to the worker. Changing the ROS declaration alone would give code that constructs the configuration directly a different default. Keep the existing parameter key and units.
- Update both camera templates that set an explicit target. Relying on the C++ default for these templates would leave their YAML values at 12 Mbps. The camera launch file and packaging script already select a template, so use those existing paths to carry the updated value.
- Keep the original five-minute board validation at its explicit 12 Mbps setting. Changing that historical test rate would misidentify the load used for the existing evidence. Validate the 90 Mbps parameter and its precedence in the ROS regression using its simulated camera source.

For example, enabling recording and omitting `recording.bitrate_bps` requests 90 Mbps. Setting `recording.bitrate_bps` to `12000000` in the startup YAML continues to request 12 Mbps.

## Risks / Trade-offs

At 90 Mbps, the nominal video data rate is approximately 40.5 GB per hour before container overhead and variation in the actual output. The existing 20 GiB cap holds approximately 32 minutes of nominal video from empty. The current storage protections still stop recording when a limit is reached.

Container tests can verify the startup default and forwarding behavior with a simulated camera. Report hardware encoder, camera, and display checks separately when performed.

## Migration Plan

A configuration that omits the bitrate gets the new default when it starts with the updated application. An existing configuration with an explicit bitrate keeps that value. To retain 12 Mbps with a newly copied template, set `recording.bitrate_bps` to `12000000` before restarting the node.
