# Task 5.3 Board Validation, 2026-12-17

This record covers task 5.3 of [Tasks](./tasks.md): continuous HDMI preview and
recording running together on the production RK3576 board, with bag readback and
board/runtime evidence. It supersedes the "Production HDMI check" section of
[Validation](./validation-20261217.md), which recorded the check as unavailable on
`firefly1` because that board has no HDMI connection and no SC233HGS camera.

## Source and candidate identity

- Repository revision: `69cf9ed2cd26749dba5abad4ed485fd24685f930` on
  `codex/replace-rotation-kalman-filter`, plus this change's uncommitted working-tree edits.
- One source fix was needed during this task. `src/drone_tracker_node.cpp` assigned the
  RK3576-only `observation_active_` flag on the shared end-of-input path, so the
  `drone_tracker_jetson_config` target failed to compile. The assignment is now inside
  `#ifdef DRONE_TRACKER_RK3576`, which leaves Jetson behavior unchanged.
- Build and test command:
  `DOCKER_CONTEXT=colima-ros2-arm64 ./build.sh --backend arm64 --test --jobs 4 --quadrotor-msgs /Users/mazhehua/projects/nickluo/quadrotor_msgs`
- Result: exit status 8. The build succeeded and 75 of 79 CTest tests passed. The four
  failures are `recording_startup_inspect_tests`, `offline_generate_fixture`,
  `tracking_regression_python`, and `offline_core_tests` (not run because its fixture
  dependency failed). All four fail because the container has no `ffmpeg` executable on
  `PATH`; they are container environment gaps, not test assertion failures.
- Build image: `drone-tracker-rk3576:humble-arm64-rknn2.3.2`, image ID
  `sha256:620524fe768a8c7664a24c40504c86dfea35538d53b2da63b6dbf4cc4849293d`. Only images
  already stored in the `colima-ros2-arm64` context were used.
- Candidate executable SHA-256:
  `f4578c8431aeb9018c8c37d380db45347d49a287673628b04bd698d594870682`. The staged copy on
  the board has the same checksum.

## Board, runtime, and deployment evidence

- Board: `HZ-RK3576_WuKong Board`, hostname `hzhy`, reached as `ssh firefly-production`.
- OS and kernel: Ubuntu 22.04.5 LTS aarch64, `6.1.141-rt36 #21 SMP PREEMPT_RT`.
- Toolchain on the board: GCC/G++ 11.4.0, CMake 3.22.1, Python 3.10.12.
- CPU: 8 online cores (`0-7`, 4 Cortex-A53 and 4 Cortex-A72).
- Memory: 3.8 GiB RAM, no swap. Storage: `/dev/root` ext4, 57 GiB total, 30 GiB free.
- Camera topology: `/dev/video22` is `rkisp_mainpath` on `rkisp-vir0` (`/dev/media2`),
  NV12 1920x1200. The SC233HGS sensor is the configured production input.
- Display and NPU: `/dev/dri/card0` and `/dev/rga` are `root:video` mode `crw-rw----`;
  `card0-HDMI-A-1` reports `connected`. The RKNPU driver is `rknpu 0.9.8` bound to
  `27700000.npu`; there is no separate `/dev/rknpu*` node. The tracker runs as root, so
  these permissions allow capture, display, and NPU access.
- System RKNN Runtime: `/usr/lib/librknnrt.so` (also resolved as `/lib/librknnrt.so`).
  The library's own version string is
  `librknnrt version: 2.3.2 (429f97ae6b@2025-04-09T09:09:27)`, and its SHA-256 is
  `d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`. This matches the
  checksum pinned in `dockerfiles/Dockerfile.rk3576-humble-amd64`. `rknn_server.service`
  does not exist on this board, so the version and checksum were read directly from the
  shared library, independently of any RKNN server service.
- Model files, reused byte-identically from the production installation:

  | Role | Path | SHA-256 |
  |---|---|---|
  | YOLO detector | `/opt/drone_tracker/models/balloon_best_20261207.rknn` | `5cc809cc10f11285e15613bb1febdefa654325582dd73d4ee84cf6df8922b178` |
  | Template backbone | `/opt/drone_tracker/models/fp16/template_backbone.rknn` | `622f36f606a51d4fa6514856fefb1afea79218d45d2af4f3c3ced84ce3c52ca2` |
  | Search backbone | `/opt/drone_tracker/models/fp16/search_backbone.rknn` | `9ca8cc19dd0de798a3075c0f797ad4508362d9c297f9a1f04e784c34bfdc9f44` |
  | Head | `/opt/drone_tracker/models/fp16/head.rknn` | `2ffad600a875ab04332140a59248285bfa5c23b1cc3b32c6dbb9486165494889` |

- Candidate configuration: [board-candidate-camera.yaml](./evidence/board-candidate-camera.yaml)
  is `parameters/rk3576_sc233hgs_production_params.yaml` with `tracker.yolo_engine` set to
  the board's existing detector model. It contains no `publish_prediction`,
  `los.rate_filter_tau`, or `bag.topics.target_los` keys. `enable_dcf` is `false`, as in the
  production profile; both DCF settings were compared during replay in task 5.2.
- Deployment state before and after the run: `drone-tracker.service`,
  `drone-tracker-diagnostics.service`, and `drone-interceptor.service` were `active` and
  `enabled`; `lightdm.service` was `inactive` (`indirect`). The production release stayed
  `/opt/drone_tracker/releases/bundle-20261208T123552Z-21276`, its node SHA-256 stayed
  `e392ae430abd5c67c0b5eacf6cafb61f841ec1199f621ea0986348a0886ee26c`, `camera.yaml` stayed
  `e4cacd0992367b1d25bf02eb79072b31c00e5c322cecbba0ba46dd0e2d355bbc`, and the CPU policy
  stayed `95604fdb423e9dfd7d8d4b427a2a1f39fb112825875b208e09e9dab6fad5cfbc`, which is
  identical to `deployment/cpu-affinity.yaml`.

## How the candidate was run

The candidate was staged in `/home/hzhy/rrkf-5-3-20261217/` on the board. Following the
deployment guide for candidate camera/HDMI checks, the production release, CPU policy, and
system RKNN library were not modified. `drone-tracker.service` and
`drone-tracker-diagnostics.service` were stopped for the run and started again afterwards.
The separate `drone-interceptor.service` kept running on the default ROS domain; the workload used an
isolated random ROS domain with `ROS_LOCALHOST_ONLY=1`.

The driver was `src/recording/tests/board_workload.py`, copied to the staging area with
these fixture-only changes. The node binary and its behavior were not changed.

1. The diagnostic collector path points at the staged `rk3576_diagnostic_worker`, so the
   collector and node share diagnostic format version 2.
2. The trigger publisher uses reliable depth 10, and each ON/OFF is confirmed by watching
   for `Tracker trigger received` in the node log, republishing after 250 ms if needed.
   The node subscribes to triggers best-effort with depth 1, so a single datagram can be
   lost under load. Repeated ON/OFF are idempotent by contract.
3. The node runs as `taskset -c 2,4-7` with
   `DRONE_TRACKER_CPU_CONFIG=/opt/drone_tracker/config/cpu-affinity.yaml`, the installed
   production policy. Fixture publishers run on CPUs 0, 1, and 3, leaving CPU 2 to the
   production `topic_recording` role.

Command, run from the staging directory with ROS Humble and the staged install sourced:

```bash
python3 tests/board_workload.py \
  --binary /home/hzhy/rrkf-5-3-20261217/install/drone_tracker/lib/drone_tracker/drone_tracker_node \
  --config /home/hzhy/rrkf-5-3-20261217/config/camera.yaml \
  --output /home/hzhy/rrkf-5-3-20261217/out/expanded-20 \
  --profile expanded --rounds 20 --active-seconds 4
```

Two preliminary runs (`out/smoke`, `out/smoke2`) are not acceptance evidence. Without the
production CPU policy, the node lost one OFF datagram and the recorder reported heavy
best-effort `middleware_lost` on the high-rate fixture topics, so those bags were
`incomplete`. Applying the production role-pinned CPU policy removed both problems. Those
directories remain on the board for reference.

## Acceptance results

- Workload exit status 0, reported in [workload.json](./evidence/board-expanded-20-workload.json).
- Process duration 145.71 seconds, below the 180-second per-run limit.
- 20 ON/OFF rounds in one process. All 20 ON and all 20 OFF triggers were acknowledged on
  the first attempt; no republish was needed.
- Combined ON-window time was 127.62 seconds, above the required 60 seconds of joint
  tracking, recording, and HDMI load.
- Camera capture started once for all 20 rounds; it was not reopened per round.
- All 20 bags closed with `phase=complete`, `end_reason=user_off`, zero `middleware_lost`,
  and zero queue drops. `readback.py` read all 20 bags and exited 0
  ([readback.json](./evidence/board-expanded-20-readback.json)).
- [board_session_check.py](./board_session_check.py) reported 0 errors across the 20
  sessions ([session-check.json](./evidence/board-expanded-20-session-check.json)):
  - Every session contains both raw IMU streams, `/mavros/imu/data` and `/fpv/gimbal`,
    with at least 295 messages per stream per round.
  - Every session ends with the invalid OFF control box: empty `frame_id`, empty `id`,
    and a timestamp at or after the last frame observation.
  - 6,706 frame boxes were recorded, and none sort after the OFF trigger timestamp.
  - Frame timestamps increase strictly within a round and across rounds 1 through 20, so
    no old-round observation appears in a later session.
  - No `/fpv/target_los` topic metadata exists in any bag.
- Diagnostic export confirms 20 `ControlBboxStart` and 20 `ControlBboxEnd` events with
  round IDs 1 through 20, and 6,726 `ObservationBbox` events, which equals 6,706 frame
  observations plus 20 OFF control boxes. This distinguishes the OFF control box from
  ordinary invalid frame boxes.
- HDMI preview continued outside tracking rounds. Before the first ON, timing windows show
  `preview_submitted=43` and `60` with `tracking_submitted=0`. After the final OFF, windows
  show `preview_submitted=60` with `tracking_submitted=0`, and stream counters advance
  `preview_submitted` from 1720 to 1728 while `paired_submitted` stays at 6706.
- No ROS preview images were produced: `/fpv/tracker_image` had `attempted=0` in every
  session, and no bag contains that topic.
- OFF control-to-display latency never exceeded 22.826 ms across the 13 sampled TRK OFF
  display transitions, below the 500 ms acceptance limit.
- Independent camera video recording stayed healthy: `phase=finished` for every round,
  `encoded` equals `written`, `dropped=0`, and no `phase=failed` or `Bag incomplete` line.
- Resources were stable at every OFF: 21 threads and 54 file descriptors, with RSS
  oscillating between 219,340 and 239,644 KiB and no monotonic growth.
- One camera driver `sequence_gaps=1` was reported for the whole run (8,625 frames read,
  `queue_dropped=0`). This is a driver-level frame index discontinuity, not a recorder or
  publication gap.
- The full node log is [board-expanded-20-tracker.log](./evidence/board-expanded-20-tracker.log).

## Restoration and remaining limits

After the run, both tracker services were restarted. They are `active` and `enabled` with
`NRestarts=0`, the production node again holds DRM master, and the production executable,
configuration, CPU policy, and system `librknnrt.so` checksums are unchanged.

- The camera scene contained no trackable target, so all 6,706 frame boxes were invalid.
  Live valid-box geometry was not exercised on this board. Valid-box behavior is covered by
  the tracking and ROS tests in task 5.1 and by the matched replays in task 5.2.
- The workload used fixture publishers for the recording catalog in an isolated ROS domain.
  The test exercised the tracker and its recorder on the bench. The workload issued no commands to the aircraft or to the separate board service.
- NPU device-memory usage was not measured separately from process RSS.
- The four FFmpeg-dependent container tests listed above were not rerun on the board.
- The project and build image provide no clang-tidy configuration or binary, so the guard
  edit was checked by the ARM64 build's compiler diagnostics rather than a separate lint run.

## Verify-fix step 2 current-source rerun

This section applies task 5.3 to the repaired source reviewed during verify-fix step 2.
It does not reuse the earlier candidate's result as evidence for this source state.

### Source, build, and workload identity

- Repository revision: `69cf9ed2cd26749dba5abad4ed485fd24685f930` on
  `codex/replace-rotation-kalman-filter`, plus the change's uncommitted working-tree edits.
- Candidate node SHA-256:
  `2930f5548051879111337107784df8f844e0d03af0e5598ee9062165f547a57a`.
  The staged board copy has the same checksum.
- Build command:
  `DOCKER_CONTEXT=colima-ros2-arm64 ./build.sh --backend arm64 --test --jobs 4 --quadrotor-msgs /Users/mazhehua/projects/nickluo/quadrotor_msgs`
- Build result: exit status 8 after a successful ARM64 build. CTest passed 75 of 79 tests.
  The only failures were `recording_startup_inspect_tests`, `offline_generate_fixture`,
  `tracking_regression_python`, and the dependent `offline_core_tests`. The build image has
  no `ffmpeg` executable on `PATH`. The new DCF candidate/delayed-comparison regression and
  the long realtime-source test passed in this run.
- Build image: `drone-tracker-rk3576:humble-arm64-rknn2.3.2`, image ID
  `sha256:620524fe768a8c7664a24c40504c86dfea35538d53b2da63b6dbf4cc4849293d`.
- The candidate configuration is [board-candidate-camera.yaml](./evidence/board-candidate-camera.yaml),
  SHA-256 `b382e45fd361aff1b4a4a0e70f42331e2f83b51d762ea406f3d7a7e7266132f8`.
  A YAML object comparison confirmed that it is the current production template with only
  `tracker.yolo_engine` changed to the board's existing detector path.
- The four production model files were unchanged. Their paths and SHA-256 checksums are
  listed in the model table above.
- The preserved workload driver is [board-verify2-workload.py](./evidence/board-verify2-workload.py),
  SHA-256 `47a5a968d7f4524c01cb6134e4a96ddedaf4965941aa8e5c7fd8522342754de4`.
  It uses the staged diagnostic worker, reliable depth-10 trigger publication, explicit
  acknowledgment, the installed production CPU policy, and an isolated ROS domain.

The accepted command was run from `/home/hzhy/rrkf-verify2-20261217` on
`firefly-production` after sourcing ROS Humble and the staged installation:

```bash
python3 tests/board_workload.py \
  --binary /home/hzhy/rrkf-verify2-20261217/install/drone_tracker/lib/drone_tracker/drone_tracker_node \
  --config /home/hzhy/rrkf-verify2-20261217/config/camera.yaml \
  --output /home/hzhy/rrkf-verify2-20261217/out/expanded-20-pinned \
  --profile expanded --rounds 20 --active-seconds 4
```

The driver sets `DRONE_TRACKER_CPU_CONFIG=/opt/drone_tracker/config/cpu-affinity.yaml`.
The node log confirms `CPU policy loaded mode=role-pinned` and readback of the production
roles, including `topic_recording=2`, `control=4`, `tracking=4`, `yolo=5`, `display=6`,
and `capture=7`. Fixture publishers remain on CPUs 0, 1, and 3.

### Board and runtime recheck

The board remained `HZ-RK3576_WuKong Board`, hostname `hzhy`, Ubuntu 22.04.5 LTS aarch64,
kernel `6.1.141-rt36 #21 SMP PREEMPT_RT`, with GCC/G++ 11.4.0, CMake 3.22.1, and Python
3.10.12. Eight CPUs were online. It had 3.8 GiB RAM, no swap, and 30 GiB free root storage.

`/dev/video22` remained `rkisp_mainpath` on `/dev/media2`, NV12 1920x1200. HDMI-A-1 was
connected. `/dev/dri/card0`, `/dev/rga`, and the camera devices were `root:video` with
group read/write permissions; the candidate ran as root. RKNPU driver 0.9.8 was present.
`/usr/lib/librknnrt.so` independently reported version 2.3.2 and SHA-256
`d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`, matching the
SDK recipe baseline. `rknn_server.service` does not exist.

### Acceptance results

- [Workload](./evidence/board-verify2-workload.json) exited 0 with no errors. Its duration
  was 144.777 seconds, below the 180-second limit. Twenty rounds produced 126.696 seconds
  of combined ON load, above the required 60 seconds. All 20 ON and 20 OFF triggers were
  acknowledged on their first attempt.
- All 20 bags closed with `phase=complete`, `end_reason=user_off`, zero queue drops, and
  zero middleware loss. [Readback](./evidence/board-verify2-readback.json) read all 20 bags
  and exited 0. [Session checks](./evidence/board-verify2-session-check.json) reported 0
  errors. Each round contained both raw IMU streams, with at least 232 `/mavros/imu/data`
  and 231 `/fpv/gimbal` messages.
- The session checker found 6,641 frame boxes, strictly increasing timestamps within and
  across rounds, one final empty invalid control box per round, no boxes after OFF, and no
  `/fpv/target_los` metadata.
- [Diagnostic summary](./evidence/board-verify2-diagnostics-summary.json) contains 6,661
  `ObservationBbox` events, equal to 6,641 frame boxes plus 20 OFF controls. It contains
  20 `ControlBboxStart`/`ControlBboxEnd` pairs for rounds 1 through 20, no LOS events, and
  no incomplete-evidence marker. Every `RunStart` advertises standalone protocol marker 3.
- Preview ran before ON and after OFF. The final post-OFF timing windows submitted 60
  preview frames per second with no tracking frames. Stream counters advanced preview from
  1855 to 1924 while `paired_submitted` remained 6641. `/fpv/tracker_image` had
  `attempted=0` in every session.
- All 20 live OFF transitions had control-to-display latency at most 26.248 ms, below the
  500 ms limit. The separate final process-stop transition was not counted as an OFF
  tracking-round measurement.
- All 20 independent camera-video rounds finished with `encoded == written` and
  `dropped=0`. No bag, diagnostics, or camera-recording failure occurred. The camera read
  8,560 frames with `queue_dropped=0` and `sequence_gaps=0`.
- After startup, process samples had 20 or 21 threads and 47 to 56 file descriptors as
  sessions opened and closed. RSS peaked at 241,380 KiB and finished at 232,780 KiB.
  NPU device memory was not separately measured.
- The complete node output is [board-verify2-tracker.log](./evidence/board-verify2-tracker.log).

### Discarded attempts and restoration

Three earlier workload directories under the same staging root are not acceptance
evidence. All three omitted `DRONE_TRACKER_CPU_CONFIG`, which left the node without its
role-pinned production policy. They encountered trigger retries and middleware loss. One
of them was stopped after the source review identified a further DCF-off comparison
repair. A separate one-round pinned smoke verified the corrected fixture before the
accepted run. None of these directories is used for the acceptance counts above.

After the accepted run, `drone-tracker.service`, `drone-tracker-diagnostics.service`, and
`drone-interceptor.service` were `active` and `enabled` with `NRestarts=0`. The production
node held DRM master again. Its release remained
`/opt/drone_tracker/releases/bundle-20261208T123552Z-21276`; production node SHA-256
`e392ae430abd5c67c0b5eacf6cafb61f841ec1199f621ea0986348a0886ee26c`, camera
configuration, CPU policy, and system Runtime were unchanged.

The camera scene still contained no trackable target, so all frame boxes were invalid.
Valid-box behavior remains covered by the tracking/ROS tests and task 5.2 replay. This was
not a flight test. The four FFmpeg-dependent container checks and separate NPU-memory
measurement remain unavailable, and the build image has no clang-tidy binary for a
matching compile-database lint run.

## Independent production reruns, 2026-12-18

The [step 4 report](./verification-20261218.md#production-board-and-recovery)
records new runs on the same production board for the incoming node
`b9eb7a14` and the repaired node `ce1bdaa3`. Each completed 20 ON/OFF rounds
and more than 64 seconds of uninterrupted tracking, HDMI and recording.
The [initial](./evidence/verify4-initial-rounds.csv) and
[repaired](./evidence/verify4-final-rounds.csv) results include every main
round. All 46 bags across the two main runs and four controls passed readback.
The original deployment was restored and checked. No valid target was detected in the
live scene. See the report for replay results and the limits of this evidence.
