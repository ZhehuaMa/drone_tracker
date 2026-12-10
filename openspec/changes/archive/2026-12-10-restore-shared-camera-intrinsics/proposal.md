# Proposal

## Why

Users change camera lenses between runs, but RK3576 tracking keeps using focal values copied into a configuration file. Those stale values distort the conversion from target pixels to viewing directions and motion predictions; the node should calculate them from the lens and pixel size when no override is supplied.

## What Changes

- Share focal-value resolution between the Jetson and RK3576 ROS nodes. A camera intrinsic is a value used to convert image pixels into camera directions. Calculate each omitted `camera.fx` or `camera.fy` from `mv_camera.focal_length_mm`, `mv_camera.pixel_size_um`, reference dimensions, and the actual delivered frame dimensions.
- Preserve finite positive focal overrides as values in delivered-image pixels. Reject an explicitly supplied invalid value instead of treating it as absent.
- **BREAKING**: Calculate the image center on both platforms as `cx = width / 2.0` and `cy = height / 2.0`. Remove the ROS `camera.cx/cy` inputs and report a migration error when an old configuration supplies them.
- Comment out focal overrides in the three RK3576 ROS parameter templates. Supply intentional physical-camera placeholders in the video template, and explain how to fill them for the camera that recorded that video. Preserve existing Jetson physical-camera profiles.
- Give tracking prediction and RK3576 line-of-sight output the same resolved values. Line of sight means the direction from the camera to the target.
- Record finite effective intrinsics and whether each focal value was calculated or supplied. Preserve the recording metadata consumed by regression preparation.
- Keep standalone `replay_fp16.yaml`, `replay_int8.yaml`, their four-value calibration schema, and historical evidence unchanged.

For example, a native 1920 by 1200 camera with 3 micrometer pixels and a 4 millimeter lens calculates `fx = fy = 1333.333...` and center `(960, 600)`. Changing only the lens parameter to 8 millimeters and restarting changes the calculated focal values to `2666.666...`; users no longer need to copy new pixel focal values into YAML.

## Capabilities

### New Capabilities

- `camera-intrinsics`: Shared ROS focal-value precedence, physical derivation, image-center calculation, configuration validation, and effective calibration metadata.

### Modified Capabilities

- `rk3576-ros-camera`: Replace the requirement for four explicit intrinsics with shared focal resolution and a calculated center.
- `rk3576-ros-video`: Permit physical-camera derivation for recorded ROS video, require the relevant recording-camera inputs when deriving, and retain direct focal overrides.
- `target-observations`: Use one resolved calibration for prediction and line-of-sight output while retaining delivered-image coordinates.

## Impact

- Change `src/drone_tracker_node.*`, add a portable intrinsics helper, and update affected test fixtures and CMake test registration. Remove the obsolete RK3576-only explicit-intrinsics block and Jetson-only formula block.
- Update the three RK3576 ROS parameter templates, their launch descriptions, `parameters/README.md`, and affected platform documentation. Adapt the ROS regression entry point if it forwards legacy center parameters from frozen metadata; preserve historical files.
- Preserve the existing frame-source, capture, model, queue, and thread ownership boundaries. The shared helper introduces no hardware SDK dependency.
- Validate the portable calculation, both ROS build paths, effective recording metadata, and targeted RK3576 testing-board startup. Testing-board evidence does not establish production-board acceptance or measured optical accuracy.
