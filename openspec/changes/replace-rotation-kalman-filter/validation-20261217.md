# Validation Record

## Source and build identity

- Source revision: `69cf9ed2cd26749dba5abad4ed485fd24685f930`
- Branch: `codex/replace-rotation-kalman-filter`
- Build image: `drone-tracker-rk3576:humble-arm64-rknn2.3.2`, SHA-256 `fbb866efa13b3688aee0ae26ca9cfeb7979585c1335d06940915487277696f30`
- Build command: `./build.sh --test --backend arm64 --jobs 2 --quadrotor-msgs /Users/mazhehua/projects/nickluo/quadrotor_msgs`
- Build status: exit 8. The ARM64 build itself succeeded; 10 CTest invocations still failed in this container before targeted fixes and environment-specific reruns.

## Software environment

- Host OS: macOS ARM64 with Docker Desktop
- Container OS: Ubuntu 22.04 ARM64
- ROS 2: Humble
- Compiler: GCC 11.4.0
- OpenCV: 4.5.4
- Python: 3.10.12
- FFmpeg: 4.4.2 in the container; some container tests still expected a full FFmpeg feature set that the private build did not provide
- RKNN Runtime: 2.3.2, SHA-256 `d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`

## Relevant tests

The following ARM64 tests passed after the source fixes in this change:

- `diagnostic_tracker_tests`
- `baseline_rknn_nanotrack_backend_tests`
- `offline_input_transport_tests`
- `ros_video_tests`
- `ros_continuous_camera_tests`
- `target_observation_tests`
- `recording_catalog_policy_tests`
- `recording_transport_tests`
- `recording_affinity_tests`
- `recording_writer_tests`
- `osd_presenter_tests`
- `osd_layout_tests`
- `osd_hud_style_tests`
- `osd_rssi_tests`
- `osd_telemetry_tests`
- `ros_osd_telemetry_tests`

The following container checks were unavailable or remained environment-dependent:

- `deployment_diagnostics_tests` and `deployment_install_policy_tests`: the container exposed only CPUs 0-5, while the tests required the production CPU 6/7 policy.
- `recording_startup_inspect_tests`, `offline_generate_fixture`, and `tracking_regression_python`: FFmpeg was present but the container build lacked required muxers, filters, or command options.
- `ros_video_tests`: passed when run serially, but parallel CTest invocations with the same ROS domain produced cross-test discovery collisions.

## Matched replay validation

Board: `firefly1`

- Board model: `Firefly ROC-RK3576-PC-EXT Linux HDMI`
- Kernel: `6.1.141-rt52`
- Toolchain: GCC 11.4.0, CMake 3.22.1
- RAM: 7.7 GiB
- Filesystem: 51 GiB total, 17 GiB free
- CPU cores: 8
- Deployment state: no `drone-tracker.service`, `drone-tracker-diagnostics.service`, or `drone-interceptor.service` unit; `rknn_server.service` and `lightdm.service` were enabled and stopped only during the test.
- NPU Runtime: 2.3.2, SHA-256 `d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`
- Display topology: `/dev/dri/card0` is in the `video` group, `/dev/rga` is in the `video` group, and the HDMI connector is reported disconnected.
- Camera topology: `m00_b_mvcam 4-003b` provides a 1920x1200 Y8 path; no SC233HGS sensor is attached.

Replay tool: `rk3576_tracker_replay`

Model identity:

- YOLO: `balloon_yolov8n_indoor_finetune_20261210_mixed_int8_fp16.rknn`, SHA-256 `38f7cd701b89d2f826b0656647ec3c6c3571ccd1e31789365ad0a7ced3d59a93`
- Template Backbone: `template_backbone.rknn`, SHA-256 `622f36f606a51d4fa6514856fefb1afea79218d45d2af4f3c3ced84ce3c52ca2`
- Search Backbone: `search_backbone.rknn`, SHA-256 `9ca8cc19dd0de798a3075c0f797ad4508362d9c297f9a1f04e784c34bfdc9f44`
- Head: `head.rknn`, SHA-256 `2ffad600a875ab04332140a59248285bfa5c23b1cc3b32c6dbb9486165494889`

All runs used the same models and configuration except `tracker.enable_dcf`.

| Case | Visible frames | DCF off IoU 0.50 | DCF on IoU 0.50 | DCF off coverage | DCF on coverage |
|---|---:|---:|---:|---:|---:|
| `20261117-1535` | 866 | 99.31% | 96.54% | 99.54% | 99.42% |
| `20261117-1536` | 675 | 91.56% | 73.93% | 94.07% | 94.52% |
| `20261117-1547` | 955 | 92.36% | 88.06% | 95.29% | 94.97% |
| `20261117-1613-01` | 468 | 92.31% | 89.10% | 98.93% | 99.15% |
| `20261117-1613` | 1065 | 99.62% | 99.53% | 99.62% | 99.72% |
| `20261117-1636` | 1413 | 96.67% | 5.52% | 99.72% | 94.27% |

The six cases include rapid target motion, short label dropouts, scale changes, and edge-adjacent targets. The candidate replay produced no crop fallback events and no large false-jump candidates in the selected runs.

## Production HDMI check

The selected board was reachable, but its HDMI connector was reported as disconnected and unavailable for exclusive ownership. The node rejected startup with:

`OSD requested connector or progressive HDMI mode unavailable`

Therefore, continuous HDMI plus recording workload with 20 ON/OFF rounds and 60 seconds of combined load could not be completed. This hardware check is recorded as unavailable.

The board identity, OS, kernel, toolchain, memory, storage, device topology, deployment state, NPU permissions, and display permissions were inspected before the unavailable check. The shared `librknnrt.so` version and SHA-256 matched the pinned SDK recipe independently of `rknn_server`.

## Update: task 5.3 completed on the production board

The unavailable check above applied to `firefly1`. Task 5.3 was later completed on
`firefly-production`, which has a connected HDMI output and the SC233HGS production camera.
See [Board validation](./board-validation-20261217.md) for the 20-round combined HDMI and
recording run, bag readback, and board evidence.

That run required one source fix: the shared end-of-input path in
`src/drone_tracker_node.cpp` now guards the RK3576-only `observation_active_` assignment
with `#ifdef DRONE_TRACKER_RK3576`, because the Jetson configuration target did not compile.
The rebuilt candidate passed 75 of 79 CTest tests; the four remaining failures are container
checks that need an `ffmpeg` executable on `PATH`.
