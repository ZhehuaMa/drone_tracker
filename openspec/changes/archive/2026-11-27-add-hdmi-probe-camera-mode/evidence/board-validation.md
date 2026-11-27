# Production RK3576 HDMI probe validation

The board command sequence completed on 2026-11-23 at 17:45 China Standard Time. The validation process used the live SC233HGS camera and the connected HDMI display. The [command output](board-commands.txt) records the device checks, commands, exit statuses, frame counts, and service restart.

## Source and build identity

- The probe was built from the `rk3576` checkout at `72df58362746c5013724dd1eef109d5c968a69bd` with the implementation described by this OpenSpec change. `src/platform/rk3576/osd/hdmi_probe.cpp` had SHA-256 `41496d07bdd48ba0a10d3a0beee0a1a792e5353cb2221466b61d3745670a6e53`. Its adjacent `CMakeLists.txt` had SHA-256 `7ad3748d51d2c972608e3d76155640c8276ba37606fe3a1f3b571f39471786eb`.
- The x86-64 build host ran `./build.sh --test` in the pinned Docker image `sha256:025d0aa88983b0646a1b7a4d25cbc13dc96a6206e0148475bbfd5fad15057421` with the GNU 11.4.0 ARM64 cross-compiler. Its `osd_hdmi_probe` ELF build ID was `2396fdf2d096c111e934177adfcb3cf96f76582d`. Local and board SHA-256 matched at `a810be21745e48dd33514081ea13838173fcf615afbbb42703161c2ce3fc1add`.
- `readelf -d` on the host and `ldd` on the board confirmed the full probe uses YAML, OpenCV and the display libraries. The probe has no ROS or RKNN runtime dependency. Neither the host nor the pinned image provided `clang-tidy` or `clangd`.
- A separate ARM64 cross-build of `src/osd` with `-DCMAKE_TOOLCHAIN_FILE=/opt/toolchains/aarch64-humble.cmake -DDRONE_TRACKER_BUILD_OSD=ON` built the standalone `osd_hdmi_probe` target, exit `0`. Its `--camera /nonexistent/camera.yaml` command under ARM64 emulation reported that camera support was unavailable, exit `1`. Its `1 1` command reached the HDMI device open and reported that the container had no `/dev/dri/card0`, exit `1`. The standalone ELF had no YAML, ROS or RKNN runtime dependency.
- The final `./build.sh --test` run exited `0`. All 73 ARM64 CTests passed in 203.95 seconds, including `osd_presenter_tests`, `osd_geometry_tests`, `osd_layout_tests`, and `osd_hud_style_tests`. The separate native resource-limit test also passed. The OSD tests cover frame handling and the box graphics produced by the shared renderer.

## Board and input

- `ssh firefly-production` reached `hzhy`, an HZ-RK3576_WuKong Board running ARM64 Ubuntu 22.04.5 and kernel `6.1.141-rt36`. The board reported GCC 11.4.0, glibc 2.35, 3903 MiB RAM, and a 57 GiB root filesystem with 550 MiB available. The probe ran from a scratch directory on the board's 2 GiB `/tmp` memory filesystem.
- The active deployment was `/opt/drone_tracker/releases/bundle-20261029T063135Z-33352`. The deployed `drone_tracker_node` SHA-256 was `5179ca225955c03efaa1494fdf0f9cd1e1d0b9ff3ce9e99efee126b37825a186`. The deployed `/opt/drone_tracker/config/camera.yaml` SHA-256 was `bd988d875d03cb88376ddb08fb1da019db818c515567ca13e780b604c70457b3` before and after the checks.
- The configuration selected `/dev/video22` (`rkisp_mainpath`) with media device `/dev/media2` and entity `m00_b_sc233hgs 0-0030`. The camera used continuous capture at 1920×1200 and 60 fps with four driver buffers. The renderer connected to `/dev/dri/card0` at `HDMI-A-1`, 720×480 and 60 Hz. The connected display's identification data had SHA-256 `65d5d9ee456cb46c13dfdf7d8e248d0079a6d9af18bae10d90b4137903d136de`.
- The camera, media controller, DRM card, RGA and system DMA heap were owned by `root:video` with mode `0660`. The NPU device was `/dev/dri/renderD129`, owned by `root:render` with mode `0660`, and linked to `/sys/devices/platform/27700000.npu`. The NPU driver reported `v0.9.8`. Root ran the board checks. `lightdm.service` was inactive before the trial and was not started.
- `ldconfig -p` resolved the board system library to `/lib/librknnrt.so`, backed by `/usr/lib/librknnrt.so`. Its embedded version string identified RKNN 2.3.2 (`429f97ae6b@2025-04-09T09:09:27`). SHA-256 `d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8` matched the baseline for RKNN 2.3.2 in `dockerfiles/Dockerfile.rk3576-humble-amd64:57`. The library was checked directly, independently of `rknn_server.service`.

No models participated in the probe. The restored service used its existing model configuration. Its model paths below are relative to `/opt/drone_tracker/models/`.

| Existing model file | SHA-256 |
| --- | --- |
| `balloon_best_zoo6_int8_fp16_cls.rknn` | `002b1b0a5e7476a5cc62f495997f05d2550e44697fb89c8d48913fb1ee5e06f7` |
| `fp16/template_backbone.rknn` | `622f36f606a51d4fa6514856fefb1afea79218d45d2af4f3c3ced84ce3c52ca2` |
| `fp16/search_backbone.rknn` | `9ca8cc19dd0de798a3075c0f797ad4508362d9c297f9a1f04e784c34bfdc9f44` |
| `fp16/head.rknn` | `2ffad600a875ab04332140a59248285bfa5c23b1cc3b32c6dbb9486165494889` |

## Board results

The command table uses `osd_hdmi_probe` for the staged binary. It uses `camera.yaml` for the installed camera configuration. The negative-test YAML files were created only in the scratch directory.

| Probe command | Exit status | Evidence |
| --- | --- | --- |
| `osd_hdmi_probe --camera` | `1` | Usage diagnostic. The system-call trace showed no capture or display device opens. |
| `osd_hdmi_probe --camera nonexistent.yaml` | `1` | Invalid camera configuration. No capture or display device opens. |
| `osd_hdmi_probe --camera invalid-camera.yaml` | `1` | Invalid `flip` value was rejected. No capture or display device opens. |
| `osd_hdmi_probe` under `strace` | `0` | Two generated openings displayed 20 frames each. The trace showed zero video, media, or video-subdevice opens. |
| `osd_hdmi_probe 5 2 --camera camera.yaml` | `0` | Each of two openings submitted 301 live frames and displayed 300. The probe acquired and released the display and camera for each opening. |
| `osd_hdmi_probe 30 1 --camera camera.yaml`, interrupted by `kill -INT` | `130` | The process held the camera and its display thread held DRM master before interruption. It displayed 105 frames and released both devices. |
| `osd_hdmi_probe 1 1 --camera missing-camera.yaml` under `strace` | `1` | DRM ownership and device open preceded the missing camera's `ENOENT` error. Both resources were free after the command. |

The resource checks used `fuser` for `/dev/video22`, `/dev/media2`, and `/dev/dri/card0` and checked the DRM client table for the current display owner. The original tracker service was active. `systemctl stop` and `systemctl start` both exited `0`. After restoration the tracker owned the camera file descriptor and DRM master, and `systemctl is-active drone-tracker.service` reported `active`. The stop and restart procedure left the installed tracker binary and configuration in place.

In an earlier trial a display interruption requested by the probe during its own shutdown was reported as a failure. The probe now checks for display errors before requesting shutdown. The production tracker was restored after both the earlier trial and the successful rerun.

## Observation limits

The board supplied display counters and ownership information over SSH. No observer inspected the physical screen during these commands. The validation therefore does not establish outdoor readability or visually confirm the box color or placement on the connected panel. The AR0234 path was built but was not exercised on this SC233HGS production board.
