# RK3576 codec comparison

## Test environment

- Worktree based on `3fb84c746a9dae6d33fbeeac1fbe1d0d937ae1ea` with this change. The incremental build retained an older generated bag revision field (`41406dc`). Use the actual binary digests below to identify the runs.
- ADB development board `fe0ae95011fe8386`, HZ-RK3576_WuKong, Ubuntu 22.04.5 aarch64, Linux 6.1.141-rt36, GCC 11.4, eight online CPUs, 3.8 GiB RAM, no swap, 57 GiB root with 50 GiB initially free.
- SC233HGS continuous 1920 × 1200 NV12 at nominal 60 fps. The service ran as root. The media driver exposed /dev/mpp_service and jpege. The JPEG worker held /dev/mpp_service open and loaded librockchip_mpp.so.0. Display and NPU devices were card0/renderD128 and card1/renderD129 under /dev/dri, with root and video group access.
- NPU driver 0.9.8. The resolved system /usr/lib/librknnrt.so contained the 2.3.2 version string. Its SHA-256 matched the SDK image recipe independently of the server process.
- Used the installed configuration, CPU policy, model files and ROS libraries. The existing tracker service used temporary binaries and YAML under a runtime systemd override. Localhost ROS domain 183 isolated test triggers and synthetic 40 Hz IMU messages from other applications. The IMU messages exercise timing and recording only. Display, basic diagnostics, topic recording and the board monitor stayed enabled.
- The host date was 2026-12-22. The board clock reported 2026-07-29. No clock adjustment was made during testing. Comparisons use the board's own timestamps, with monotonic time for durations.

| Input or executable | SHA-256 |
|---|---|
| drone_tracker_node | `582b1eaed7a906c79b8fb823285cda916d82dc5c91e2015dba6276d0317b943e` |
| rk3576_recording_worker | `c9eb570c289b36f55a0c5eccce33a7e155f71f3d11ccce8b9e2fa60f44191c1c` |
| librknnrt.so | `d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8` |
| balloon_yolov8n_indoor_finetune_20261210_mixed_int8_fp16.rknn | `38f7cd701b89d2f826b0656647ec3c6c3571ccd1e31789365ad0a7ced3d59a93` |
| fp16/template_backbone.rknn | `622f36f606a51d4fa6514856fefb1afea79218d45d2af4f3c3ced84ce3c52ca2` |
| fp16/search_backbone.rknn | `9ca8cc19dd0de798a3075c0f797ad4508362d9c297f9a1f04e784c34bfdc9f44` |
| fp16/head.rknn | `2ffad600a875ab04332140a59248285bfa5c23b1cc3b32c6dbb9486165494889` |

## Method

1. Select the codec, restart the tracker, wait for preview and publish ON with the same workload. Check completion after OFF or service shutdown. Compare the 70 seconds starting one second after each ON. The user shortened the test because the development board lacks active cooling.
2. Use `ffprobe -show_packets -show_streams -show_format -of json` on every segment. Pair packets in order with the frame log. For MOV, add Artist to the microsecond presentation time. For TS, add the first session capture to the 90 kHz time converted to microseconds. Check the result against each capture, including segment boundaries. Decode each segment independently.
3. Export the matching run with `rk3576_diagnostic_inspect`. Join acquisition events to the frame log by capture ID. Compare frame times, observation timestamps, serialized message headers and SQLite bag times. Separate the final OFF box from camera observations. Compare injected IMU stamps to bag rows and find the nearest saved frame inside the video interval.
4. Read the board-resource-monitor segments with the board's inspector. Restrict samples to each ON interval. CPU for a process uses one core as 100%. Board CPU averages all eight cores. Compute detection time between start and end for each request. Display measurements count submissions accepted for presentation and displayed frames from the service logs.

## Build and recovery checks

- The existing Colima ARM64 profile and image `drone-tracker-rk3576:humble-arm64-rknn2.3.2` built the candidate with `DOCKER_CONTEXT=colima-ros2-arm64 ./build.sh --backend arm64 --jobs 6` (exit 0).
- The first test preflight lacked fixture tools. The repository's `tests/tracking_regression/prepare_test_tools.sh --backend arm64` succeeded. The build with `--test` then completed compilation but CTest returned 8 because four targets depended on a general FFmpeg executable missing from PATH. With temporary ARM64 FFmpeg and FFprobe binaries on PATH in the same image, `ctest --output-on-failure` passed all 79 targets (exit 0). This included the final inspector's microsecond output clock, which avoids duplicate times from rounding during decoder verification.
- The storage test rejected an overlay filesystem as designed. On a Docker volume backed by ext4, `rk3576_recording_storage_tests /testvol/codec` and `rk3576_recording_session_tests /testvol` both exited 0. Coverage included short writes, interrupted writes, storage and synchronization errors, segment boundaries, 20 lifecycle rounds, worker termination and recovery. The inspector fixture also truncated a MOV copy. No board power interruption was performed.
- The image has no configured clang-tidy or clangd tools. The host compiler targets macOS and cannot use the container's Linux SDK paths directly. No Jetson or production flight checks were run.

## Results

The MJPEG session `a4e47a3cbeb544d5b4921826900e1921` ran for 183 seconds. The H.264 session `9d612135d6f87f1a629171bbcbe04d17` saved about 77 seconds. The synthetic publisher was interrupted at 72.4 seconds because the little-core cluster reached 109°C. Its ROS context closed before OFF could publish (publisher exit 1). Stopping the service drained the worker successfully. The H.264 camera reported one sequence gap already present before ON. Neither comparison window had a gap.

### Matched 70-second intervals

The board monitor covered monotonic seconds 246.83–316.83 and 655.45–725.45. There were no monitor gaps. The active file had an unfinalized tail outside the comparison. Each interval supplied 69 worker CPU samples, 70 memory samples and 279 disk samples.

| Metric | MJPEG quality 90 | H.264 90 Mbps |
|---|---:|---:|
| Saved frames | 4,202 | 4,201 |
| Recording drops | 0 | 0 |
| Worker mean CPU, one core | 17.12% | 20.75% |
| Worker mean resident memory | 28.80 MiB | 29.03 MiB |
| Mean CPU across board | 34.22% | 37.56% |
| Mean NPU core 0 / core 1 | 28.53% / 1.79% | 28.89% / 2.34% |
| Mean device writes including logs and bags | 10.97 MB/s | 12.82 MB/s |
| Mean device busy time | 7.04% | 8.26% |
| Frame observations per second | 49.49 | 46.69 |
| Detection time, 95th percentile | 45.55 ms | 46.08 ms |
| Tracking call time, 95th percentile | 23.04 ms | 24.13 ms |
| Displayed frames per second | 47.93 | 45.15 |
| Rejected display updates | 0 | 0 |
| SoC temperature sampled every ten seconds | 72–87°C | 87–103°C |

No service regression was evident in these samples. The board had no fan. Despite a cooldown, H.264 started hotter. Scene motion was not controlled. Differences cannot establish a general speed, thermal or file size advantage. The thermal peak and lack of cooling preclude a sustained-load conclusion. Sampled CPU frequencies reached 2016 and 2208 MHz in both runs. This does not rule out brief throttling.

### Complete-file checks

`python3 src/platform/rk3576/recording/check_timeline.py SESSION EVENTS BAG` exited 0 on both copied runs. The checked diagnostic run IDs were 14775299609473 and 18185738906969. The matching bag run IDs were 1785337309769240323_2892770286 and 1785337718024856717_4263010536.

| Check | MJPEG | H.264 |
|---|---:|---:|
| Frames decoded and matched to diagnostic captures | 10,978 | 4,621 |
| Segments | 4 | 2 |
| Video bytes | 1,773,451,736 | 875,446,440 |
| Maximum presentation error | 0 µs | 5.56 µs |
| Matched frame observations | 9,014 | 3,586 |
| Injected and recorded IMU messages | 7,320 | 2,897 |
| Largest separation from nearest frame for IMU inside video interval | 8.331 ms | 8.320 ms |

The IMU is sampled independently. Its source stamps were preserved exactly. The nearest-frame separation reflects sampling phase. Each bag had one additional terminal control box. No bag queue drops, middleware losses, timestamp fallbacks, accepted-but-unwritten records or degraded diagnostic reports were observed. The resource monitor, diagnostic collector, bridge and interceptor remained active with zero automatic restarts.

FFmpeg decoded every segment with a microsecond output clock (exit 0). The ARM64 recording inspector with `--verify-video` confirmed both startup sources and valid final commit boundaries (exit 0). All 3,602 packets of the first MOV were marked independent. Decoding its 130th JPEG by itself produced the same 2,304,000 grayscale bytes as sequential decoding. This verifies independence. A repeatable moving target and an uncompressed reference were unavailable, so the change in visible trails and the contribution of exposure blur remain unmeasured.

After the test, the temporary cooldown used demand-based CPU governors. The original performance governors and frequency limits were restored. The runtime service override was removed. The installed release (bundle-20261222T061852Z-4536) resumed preview. No candidate was permanently deployed.

The receipt-only `/fpv/tracker_state` topic had 1,147 MJPEG-run rows and 547 H.264-run rows. SQLite timestamps in insertion order never decreased. The Int8 messages contain no camera stamp, so no frame-time equality was inferred. The board's temporary test binaries and copied configuration, three generated video sessions (including the smoke test) and their three bags were removed after export. The board monitor and diagnostic histories were retained.
