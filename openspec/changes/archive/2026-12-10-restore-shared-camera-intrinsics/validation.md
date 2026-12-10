# Shared camera intrinsics validation

## Outcome and reviewed source

The shared camera calculation and ROS integration passed the supported Docker
build and all 75 CTests. Four targeted runs on the explicitly selected `firefly`
testing board passed startup, ON/OFF processing, numerical checks, and clean
process exit. This is testing-board integration evidence, not production-board
acceptance or measured optical accuracy.

Validation date: 2026-12-10, Asia/Shanghai. Source baseline:
`81570f22622843695ed68a6d08e02d86ce91cf42`, branch `rk3576`, plus the implementation
captured by [implementation-inputs.sha256](./evidence/implementation-inputs.sha256).
That manifest hashes all 24 changed/new implementation, test, configuration, and
documentation files. It includes the four new source/test files that an unstaged
`git diff` alone would omit. It excludes OpenSpec artifacts and unrelated user
inputs. Its SHA-256 is
`91f539c22b412f5f6d19591909ded72584ad6daa05dcc9620d1ecba8412c6603`.

The ARM64 node binary tested on the board and produced by the final build has
SHA-256 `2dc4fadb65cc5258f0c21995a43859a9fc73d249f2adc1d0857f54e4e9d448ac`.
There was no commit or production deployment during this validation. The earlier
branch commit and unrelated overlay inputs were preserved.

## Build and automated checks

The x86_64 host used the supported `./build.sh` Docker workflow. Its native
x86_64 GCC 11.4 cross compiler produced ARM64 binaries. ARM tests ran under the
workflow's selected QEMU runtime; native resource-limit checks ran natively.
Sources and Git mounts remained read-only, routine containers stayed offline,
and no SDK or cache-image changes were made.

The image is
`sha256:025d0aa88983b0646a1b7a4d25cbc13dc96a6206e0148475bbfd5fad15057421`.
The toolchain identity is
`f9465afa6c9fca0a6b854eeebed5d4734db3c7303862d5b3bf2a16df9443a31f`.
See [build environment](./evidence/build-environment.txt) and
[final console](./evidence/build-final.txt).

| Command/check | Exit | Result |
|---|---:|---|
| `c++ -std=c++17 -Wall -Wextra -Werror -Isrc src/tests/camera_intrinsics_test.cpp -o /tmp/drone-intrinsics-check/camera_intrinsics_tests` followed by that executable | 0 / 0 | SDK-free numerical calculation passed |
| Preferred conda-base Python `-m unittest discover -s tests/tracking_regression/tests -p test_fixture.py` | 1 | Host lacked PyYAML and FFmpeg; the supported SDK test environment was used for final coverage |
| First `./build.sh --test --jobs 6` | 8 | 74/75 CTests passed; one old fake-camera fixture reported 100x80 but left nominal dimensions at defaults |
| Final `./build.sh --test --jobs 6` | 0 | 75/75 CTests passed in 207.74 seconds; separate native resource-limit test passed 1/1 |
| `git diff --check` | 0 | No whitespace errors |

The first failed attempt is retained in [build-first.txt](./evidence/build-first.txt).
The fake-camera defaults were aligned with their reported 100x80 image size;
the intentional mismatch rejection test remains. The final run includes
portable intrinsics tests, ROS video and continuous-camera tests, partial startup
cleanup, target observations, the Jetson configuration compile path, and the
recording/regression tests. The regression Python coordinator ran 104 tests.
Its new case checks scientific notation and that provenance is not forwarded as
ROS parameters. The standalone replay YAML files, parser, and historical evidence
have no implementation diff.

No configured C++ lint target was found. `clang-tidy` and `clangd` are unavailable
on this host and in the selected SDK image. Those lint/language-server checks
were skipped explicitly; compiler checks and the configured build/tests ran.

## Testing board and runtime

Live discovery used `ssh -G firefly`, `media-ctl -d /dev/media0 -p`,
`v4l2-ctl --list-devices`, sensor control queries, device permissions, process
ownership, and current filesystem/service inspection. The board is Firefly
ROC-RK3576-PC-EXT Linux HDMI, Ubuntu 22.04.5 LTS, kernel
`6.1.141-rt52`, aarch64, with eight CPU cores, 7.7 GiB RAM, and 58.3 GiB eMMC.
The mounted root/userdata overlay had about 23 GiB free. Its installed GCC is
11.4.0. Full topology, services, memory, storage, and permissions are in the
[board inventory](./evidence/firefly-inventory.txt).

The live sensor entity is `m00_b_mvcam 4-003b`, device-tree compatible
`veye,mvcam`, driver `mvcam`, at `/dev/v4l-subdev2`. `/dev/media0` feeds native
1920x1200 Y8 frames to `/dev/video0`. The driver exposes the trigger mode,
trigger source, software-trigger button, and frame-rate controls required by
the existing AR0234 adapter. Successful capture exercised that validated
control interface. The actual silicon model remains unconfirmed; these results
do not identify the camera as SC233HGS or prove its physical pixel pitch.

The system runtime resolves `/lib/librknnrt.so` to
`/usr/lib/librknnrt.so`. Independent library inspection reports
`librknnrt version: 2.3.2 (429f97ae6b@2025-04-09T09:09:27)` and SHA-256
`d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`.
This exactly matches the runtime checksum pinned in
`dockerfiles/Dockerfile.rk3576-humble-amd64:57`. The kernel reports RKNPU driver
`v0.9.8`, also matching the documented baseline. This comparison came from the
shared library and kernel, independently of the running `rknn_server` service.
`ldd` confirms the tested node selected that system runtime. No runtime was
replaced.

`firefly` belongs to the video group; capture and NPU card permissions were
inspected. `/dev/video0`, `/dev/v4l-subdev2`, and `/dev/dri/card1` are group-video
mode 0660; `/dev/dri/renderD129` is group-render mode 0660. The node successfully
initialized the real model backend and processed inputs. No services needed to
be stopped. The test used an isolated directory, leaving existing installations
and running services in place. See [postcheck identities](./evidence/firefly-identities-postcheck.txt)
and [final state](./evidence/firefly-final-state.txt).

## Model, input, and scenario identities

The four existing models were used unchanged from the board's model directory:

| Role/file | SHA-256 |
|---|---|
| YOLO `balloon_best_zoo6_int8_fp16_cls.rknn` | `002b1b0a5e7476a5cc62f495997f05d2550e44697fb89c8d48913fb1ee5e06f7` |
| Template `template_backbone.rknn` | `622f36f606a51d4fa6514856fefb1afea79218d45d2af4f3c3ced84ce3c52ca2` |
| Search `search_backbone.rknn` | `9ca8cc19dd0de798a3075c0f797ad4508362d9c297f9a1f04e784c34bfdc9f44` |
| Head `head.rknn` | `2ffad600a875ab04332140a59248285bfa5c23b1cc3b32c6dbb9486165494889` |

Live camera runs used the same native 1920x1200 stream. Their 4/8 mm lens and
3 micrometer pixel values are intentional numerical test inputs, not claims of
measured lens or sensor calibration. The video case used the generated
641x479 MJPEG `long.mov` fixture, copied as `input.mov`, SHA-256
`82d9f56435e38a3b8aa40602f7e4822b8e4871a799ddaaba860d55872cf9463d`.
Exact YAML configurations and controller scripts are retained in
[evidence/firefly](./evidence/firefly/).

| Scenario | Effective fx / fy | Center | Publications / exit |
|---|---|---|---|
| Native camera, 4 mm / 3 micrometers | 1333.3333333333333 / 1333.3333333333333 | 960 / 600 | 62 bbox messages; exit 0 |
| Native camera, 8 mm / 3 micrometers | 2666.6666666666665 / 2666.6666666666665 | 960 / 600 | 62 bbox messages; exit 0 |
| Native camera, supplied fx=900 | 900 / 1333.3333333333333 | 960 / 600 | 62 bbox messages; exit 0 |
| Recorded video, 4 mm / 3 micrometers | 445.13888888888886 / 532.2222222222222 | 320.5 / 239.5 | 2 bbox messages; exit 0 |

Each bounded run completed in approximately three seconds. The controller waited
for a ROS parameter response, sent ON, required bbox publications, sent OFF,
then requested normal SIGINT shutdown and required exit zero. State remained
Detecting (`0`); these checks do not claim model detection quality. Camera logs
report successful control restoration. Postcheck found no camera-device users
and no remaining tracker/controller processes. Trigger mode/source/frame rate
were restored to `0 / 1 / 60`, with ROI offsets zero.

The first controller invocation exited 1 after all three camera scenarios passed:
its video assertion mistakenly expected the fake-source 100x80 dimensions.
The application had correctly reported the real 641x479 geometry. That attempt
is retained in [firefly-runs.console.txt](./evidence/firefly-runs.console.txt).
Only the video scenario was rerun with the corrected fixture expectation;
[firefly-video.console.txt](./evidence/firefly-video.console.txt) records exit 0.
The configurations, JSON results, logs, and both controller scripts remain
available for review. No model binaries or build artifacts were added to Git.

## Limits and skipped checks

- Production-board/SC233HGS capture and actual SC233HGS video-recording validation
  were skipped because this testing board has the MVCAM interface. Injected
  native-camera tests cover finite recording identity and per-axis provenance.
- Jetson hardware and a full Jetson hardware-SDK build were unavailable. The
  public Jetson ROS configuration compile path and injected tests passed in the
  supported SDK workflow.
- Optical calibration, distortion/crop/binning inference, physical exposure-time
  accuracy, flight behavior, and long-duration production acceptance were not
  evaluated. The change adds no queue, recording-thread, or device-buffer policy.
- Existing MODIFIED specification blocks retain their old length warnings in
  strict OpenSpec validation; no existing policies were trimmed to remove those
  inherited warnings. Normal validation passes.

## Verify-fix step 1 follow-up

Independent verification found one missing test for the retained Jetson
`recording.enabled=true` rejection scenario. The fix adds a negative case in
`src/tests/jetson_config_test.cpp:63`. No production source, configuration, or
tracking behavior changed in this follow-up. The original 24-file manifest
above is preserved as the source identity of the full-suite and board runs.

The current 24-file source identity is
[implementation-inputs-step1.sha256](./evidence/implementation-inputs-step1.sha256),
SHA-256 `02ad9c7658e76b88cf03a749c13931846c5bb0615ebf808e3f08855530f76351`. It differs only for the Jetson test file.

The focused rebuild used the repository's existing host build-policy functions
with the same SDK, offline container, read-only source mounts, and scoped caches:

```bash
bash -c 'set -euo pipefail; source scripts/lib/build_backend.sh; drone_build_defaults "$PWD"; drone_parse_build_options --test --jobs 6; DRONE_TEST_REGEX="^(camera_intrinsics_tests|jetson_config_tests)$"; drone_check_build_image; drone_run_repository_build'
```

The command exited 0. Both selected CTests passed (2/2 in 0.86 seconds), and
the mandatory native resource-limit check passed (1/1). See
[verify-step1-build.txt](./evidence/verify-step1-build.txt). The rebuilt production
node SHA-256 remains
`2dc4fadb65cc5258f0c21995a43859a9fc73d249f2adc1d0857f54e4e9d448ac`,
identical to the binary exercised on `firefly`. Full-suite and board checks
were not repeated because only a configuration test changed. The original
validation's hardware and unavailable lint/language-server limits still apply.
A fresh verification iteration must assess the resulting tree.
