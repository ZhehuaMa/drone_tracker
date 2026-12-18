# Independent verification of replace-rotation-kalman-filter, 2026-12-18

## Initial report before applying repairs

The branch was `codex/replace-rotation-kalman-filter` at `69cf9ed2cd26749dba5abad4ed485fd24685f930` with uncommitted changes. The SHA-256 of `git diff --binary` was `5702bde8b43056f69b8941b5bb441362cba5918106a834101c93a5c495422022`. This fingerprints the tracked diff only. Executable hashes below identify what actually ran. No prior acceptance result was carried forward.

| Dimension | Result |
|---|---|
| Completeness | Repository `spec-driven` schema, `all_done`, 18/18 checked. Read [proposal](proposal.md), [design](design.md), [tasks](tasks.md) and all eight delta files. Located 29/29 positive requirements, 9 added and 20 modified. Verified all 9 removals against their original main-spec behavior. Renames not applicable, none specified. |
| Correctness | Mapped 74 positive scenarios to implementation and test evidence. Seven warnings below. Separate real replay and production checks ran. Full image test run, valid live detections and complete physical turn classification not verified for the reasons below. |
| Coherence | Reviewed all five design decisions, ownership, SDK separation, parameters, launch overrides, tools, tests and migration guides. Marker, timing, queue and compatibility issues are counted once under correctness. Two suggestions. Jetson runtime not verified because the environment is unavailable. |

**0 CRITICAL, 7 WARNING, 2 SUGGESTION.** No missing implementation or retained removed behavior found. No archive readiness claim. All issue coordinates refer to the initial working tree, relative to the repository root.

### WARNING

1. `src/tests/ros_video_test.cpp:1331,1348-1355,1419-1425` — the seal gate had an unlimited wait. Emptying both the reader and live evidence still passed the EOF-first comparison. Bound both gates and shutdown, check the mutex from the competing thread and require two known frames plus exactly the applicable OFF message.
2. `src/replay/replay_config.cpp:213-216,250-252` and `src/platform/README.md:166` — legacy schema-1 input failed with `camera.cx: unknown field` (exit 2) before pacing could be tested. The guide still named `realtime_*`. Validate and discard recognized retired fields, retain unknown-key errors, document `prediction_*` and compare timestamps.
3. `src/target_observation.h:27` — re-anchoring, the first box after a fresh initialization, was latched only with valid geometry. An empty rectangle followed by a valid one produced an empty ID. Latch the event before geometry and time guards, consume only on the next valid box and exclude OFF.
4. `src/bag_session.h:157` — 32 queued ordinary boxes blocked the final invalid control box despite free reserved space. Use protected admission for that direct control message while preserving the global count and byte caps and same-topic ordering.
5. `tests/tracking_regression/tracking_scores.py:55`, `tests/tracking_regression/metrics.py:464` and `src/drone_tracker_node.cpp:1590` — a 50 ms processing-time offset could reject correctly joined suppression and distort lag. Join standalone evidence on capture identity, measure lag from the actual message stamp and retain the historical interpretation for older formats.
6. `src/tests/ros_video_test.cpp:378,835` — calibration and endpoint tests did not compare identical image measurements with independently varied focal length and gimbal input. Add a controlled comparison in both correlation-filter (DCF) modes and verify disabled recording never calls a hook.
7. `src/drone_tracker_node.cpp:1800` — flooring the node clock to microseconds could backdate OFF by up to 999 ns. Select the larger of exact node time and the prior stamp plus 1,000 ns. Test both branches.

### SUGGESTION

1. `openspec/changes/replace-rotation-kalman-filter/specs/rk3576-session-topic-recording/spec.md:108` and `openspec/changes/replace-rotation-kalman-filter/specs/rk3576-ros-video/spec.md:81` — rename the old pair and no-image headings to reflect the single sampled box and independent image policy described by the scenario bodies.
2. `openspec/changes/replace-rotation-kalman-filter/board_session_check.py:96-110` — an empty glob can report zero errors. Require a nonempty set and an expected count. This run checked exact counts independently.

### Coverage by delta

Counts are positive requirements / scenarios. Removal scenarios describe obsolete behavior and are excluded. No baseline was missing. Historical decoders, migration warnings and negative assertions do not create live endpoints.

| Capability | Count | Evidence and scope |
|---|---:|---|
| [Camera intrinsics](specs/camera-intrinsics/spec.md) | 1 / 2 | `src/tests/ros_video_test.cpp:378,911` covers fixed calibration and image-only prediction. |
| [Arbitration](specs/detection-tracking-arbitration/spec.md) | 3 / 7 | `src/hybrid_tracker/hybrid_tracker.cpp:160,229,258-330,382-421,526-654,752-947` and `src/hybrid_tracker/tests/diagnostic_tracker_test.cpp:1332`, `src/hybrid_tracker/tests/recovery_regression_test.cpp:127`, `src/hybrid_tracker/tests/observation_output_test.cpp:8`. One tracking-thread center filter, preserved floating size, explicit top-left coordinates, provisional smoothing, divergence reset, DCF fusion/fallback, rejected jumps, dropout and reset. The detector gets source identity and the pre-update prediction. Image eviction does not erase the comparison. Successful recovery alone rebuilds state before ordered catch-up. |
| [Continuous HDMI](specs/rk3576-continuous-hdmi-stream/spec.md) | 1 / 3 | `src/drone_tracker_node.cpp:328-356,535-724,1538-1585` and continuous-camera tests cover round isolation, late inference, preview and same-frame display. The display worker retains its own frame access. Vehicle IMU telemetry remains independent. |
| [Camera](specs/rk3576-ros-camera/spec.md) | 1 / 4 | `src/drone_tracker_node.cpp:1490-1700` and `src/tests/ros_video_test.cpp:648` cover source timing, images, valid/invalid results and blocked work. |
| [Video](specs/rk3576-ros-video/spec.md) | 3 / 16 | `src/drone_tracker_node.cpp:1200-1322,1490-1700` and `src/tests/ros_video_test.cpp:835-956,1346-1502` cover latest-frame selection, standalone interface, independent images, session failures and closing. |
| [Recording](specs/rk3576-session-topic-recording/spec.md) | 6 / 12 | `src/recording/topic_catalog.h:31`, `src/recording/recording_manager.cpp:116-180`, `src/bag_session.h:151-186` and writer/transport tests. The published box enters the writer queue directly. Raw IMUs remain subscriptions. Protected commands, final OFF, sampling, frozen catalog, storage failure and late offers checked. Removed the two-slot paired admission rule. |
| [Regression](specs/rk3576-tracking-regression/spec.md) | 7 / 16 | `tests/tracking_regression/verify_fixture.py:40`, `tests/tracking_regression/realtime_source.cpp:75`, `tests/tracking_regression/main.cpp:116`, `tests/tracking_regression/metrics.py:178,464`, `tests/tracking_regression/collect.py:155`, `tests/tracking_regression/identity.py:125`, `tests/tracking_regression/baseline.py:63` and `tools/offline/integrity.py:216`. Timed input, optional attitude, driver isolation, actual publication completion, comparability, OFF exclusion and standalone audit. Removed mandatory paired evidence. Binary format and protocol are distinct. Marker 2 retains paired decoding, marker 3 denotes standalone. |
| [Target observations](specs/target-observations/spec.md) | 7 / 14 | `src/target_observation.h:18-44` and `src/drone_tracker_node.cpp:958,1216,1590,1731,1796` cover capture stamp, floating clipped geometry, monotonic guard, marker, migration, reliable depth 10 and final invalid control. Seven removals confirmed — shared box/LOS identity and direction, rotation-rate smoothing, pose-clock selection, paired suppression/velocity reset, LOS re-anchor handling, pose rollback and startup pose tuning. |

The RK3576 sources and build inputs no longer select a rotation filter, tracking attitude history, LOS estimator or `/fpv/target_los` publisher. Jetson-only rotation code is outside this change. The RK3576 camera/video YAML files, both replay profiles, corresponding launch files, packaged recording options, diagnostics, offline tools and tracker/operations guides were checked. Retired `publish_prediction=true` is rejected with migration guidance. Display image/result pairing still refers to the same video frame. It does not denote paired ROS observations.

## Apply outcome and fault injection

The apply workflow ran only for this change because of the seven warnings. No checklist or delta was changed. **Post-repair self-assessment — 0 CRITICAL, 0 WARNING, 2 SUGGESTION.** This is not another independent verification.

- `src/tests/ros_video_test.cpp:1346-1502` now waits 2 s for events, 6 s at the gate, 4 s for OFF thread exit and 30 s around the entire test including teardown. Success and exception futures become ready at thread exit before any join. A real timeout ends only the test executable with failure. An intermediate detached fault probe crashed during ROS teardown (139), which motivated this change.
- `src/drone_tracker_node.cpp:373,1234-1235,1307-1313` guards all hooks with the recording manager. The pre-seal gate precedes locking. The second gate runs within the control lock scope. A competing OFF probes that mutex while the gate is held. The test checks one complete session, two exact timestamps and live/stored message equality. OFF first adds one invalid box and OFF trigger. EOF first adds neither.
- Twenty repetitions of both orders passed before and after repair. Removing both evidence streams previously passed. It now exits 42 in the probe. Injecting a 90 s stall now exits 1 after the 4 s guard, inside a 12 s external timeout. `imageOnlyPrediction` at line 911 checks the last valid message for a fixed 12-frame sequence and zero hook calls in both DCF modes.
- `src/replay/replay_config.cpp:216-223,259-262` accepts validated legacy values without using them. `src/target_observation.h:24-42` and `src/drone_tracker_node.cpp:1800-1804` preserve pending markers and exact OFF time. `src/bag_session.h:156-170` permits final admission at the ordinary per-topic limit. The probes changed from empty marker and rejected control to `reanchored` and admitted control. `src/recording/tests/writer_test.cpp:64-72` checks 33 writes and one ordinary drop. `tests/tracking_regression/metrics.py:464-469` and `tests/tracking_regression/tracking_scores.py:55` separate current capture timestamps from older prediction fields. The node records capture time for frame observations.

## Production board and recovery

The initial and repaired runs used `ssh firefly-production`, hostname `hzhy`, HZ-RK3576_WuKong Board, Ubuntu 22.04.5 LTS aarch64, kernel `6.1.141-rt36 #21 SMP PREEMPT_RT`, GCC/G++ 11.4.0, CMake 3.22.1 and Python 3.10.12. Cores 0–7 were online, RAM 3.8 GiB, no swap, eMMC root 57 GiB with 29 GiB free.

SC233HGS at `0-0030` feeds `rkisp-vir0` on `/dev/media2`, `/dev/video22` main path, NV12 1920×1200 at 60 Hz. HDMI-A-1 was connected on card0 at 720×480/60. Card0/renderD128 handles display, card1/renderD129 the `27700000.npu` accelerator. No separate `/dev/rknpu` was needed. The root process had access to both cards, video22, media2, RGA and MPP (`root:video` 0660) and render nodes (`root:render` 0660). Driver 0.9.8.

`ldconfig -p` and the executable dependency resolved `/lib/librknnrt.so` to `/usr/lib/librknnrt.so`. The library string was `2.3.2 (429f97ae6b@2025-04-09T09:09:27)`. SHA-256 `d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8` matches the 2.3.2 baseline in `dockerfiles/Dockerfile.rk3576-humble-amd64:3,57`. The model runtime also printed this version. No service version was used as a proxy.

| SHA-256 identity | Value |
|---|---|
| Initial node | `b9eb7a1468447676667d1b52a47e86e01d4a474942c4b238e7bd9d45a1302e7c` |
| Repaired node on board and final local install | `ce1bdaa33ec97d0a89be15783e74789421645c97a26c890d386d75d2d81e83c5` |
| Production node before and after | `e392ae430abd5c67c0b5eacf6cafb61f841ec1199f621ea0986348a0886ee26c` |
| Production camera.yaml | `e4cacd0992367b1d25bf02eb79072b31c00e5c322cecbba0ba46dd0e2d355bbc` |
| CPU affinity and diagnostics | `95604fdb423e9dfd7d8d4b427a2a1f39fb112825875b208e09e9dab6fad5cfbc` and `b02bda11a6edb74baeaec782fd43e750316df64b01b36f5d20ddf331e421be92` |
| [Candidate template](evidence/board-candidate-camera.yaml) | `b382e45fd361aff1b4a4a0e70f42331e2f83b51d762ea406f3d7a7e7266132f8` |
| Effective main configurations, initial then repaired | `c9199564afe365f367adc7be6b32cc27cc7aa1d6e1d1897249012bcc7cd73c1b` and `c950995ae54f1d1d04d339da6bcc09e3f7afb4c84201627a582873f58d4fb3aa` |
| `/opt/drone_tracker/models/balloon_best_20261207.rknn` | `5cc809cc10f11285e15613bb1febdefa654325582dd73d4ee84cf6df8922b178` |
| `fp16/head.rknn` | `2ffad600a875ab04332140a59248285bfa5c23b1cc3b32c6dbb9486165494889` |
| `fp16/search_backbone.rknn` | `9ca8cc19dd0de798a3075c0f797ad4508362d9c297f9a1f04e784c34bfdc9f44` |
| `fp16/template_backbone.rknn` | `622f36f606a51d4fa6514856fefb1afea79218d45d2af4f3c3ced84ce3c52ca2` |

The [workload driver](evidence/board-verify2-workload.py) ran with a staged diagnostic worker, 13 s initial and 11 s final pumping, 64 s for the first main ON, 1.5 s for each remaining ON, local ROS domains, role-pinned CPU settings, original-camera recording, bag saving and no debug images. IMU and other control traffic was generated locally. The live camera and HDMI were physical. The driver redirects bag, video and diagnostic paths into staging. The legacy renderer and display-disabled throughput control changed only the corresponding display option.

| Run | Domain | Rounds | Workload / unit wall seconds | First continuous load s | Frame boxes | Max OFF ms |
|---|---:|---:|---:|---:|---:|---:|
| [Initial main](evidence/verify4-initial-rounds.csv) | 66 | 20 | 154.662 / 157.090 | 64.639 | 6065 | 26.688 |
| Initial legacy | 189 | 2 | 39.708 / 42.107 | 5.816 | 701 | 35.044 |
| Initial display off | 1 | 1 | 91.181 / 93.589 | 64.740 | 3886 | N/A |
| [Repaired main](evidence/verify4-final-rounds.csv) | 93 | 20 | 152.808 / 155.252 | 64.617 | 6008 | 26.416 |
| Repaired legacy | 30 | 2 | 39.871 / 42.273 | 6.103 | 718 | 44.376 |
| Repaired display off | 95 | 1 | 90.475 / 92.871 | 64.067 | 3846 | N/A |

The CSVs give round, frame and IMU counts, first and control header timestamps in ns, first observation to control duration, receipt-to-display OFF latency, ON request to first consumed call and the logged first detector source sequence. The last field alone cannot prove saved-video membership.

- Both main runs opened the camera once on stream 1. First preview was visible in display telemetry at 344.363 / 344.186 ms from initial control. Preview continued for 11.796 / 11.967 s up to the last pre-tracking window boundary and over 12 s after the last OFF. First consumed call latency min/median/max was 103/110/118 and 101/107/118 ms. Both stayed below 500 ms for every clear-and-OFF response. No display rejection, tracking replacement, capture queue drop or sequence gap in either main run. Read/enqueued 9,131 and 9,050 frames. The display queue independently replaced 9 of 9,130 and 8 of 9,046 submissions. The slower legacy renderer replaced 1,103 of 2,234 and 1,128 of 2,276. The initial display-off control logged one driver sequence gap, with zero queue drops. The final control had none.
- Round 1 tracking-only windows at least 0.9 s long, IDs 16–76 and 17–76, gave minima of 58.99 and 59.00 displayed frames/s (limit 25). Worst window render mean 16.621 / 16.712 ms (limit 40), approximate p95 32.768 / 32.768 ms (limit 65.536) and submit-to-display mean 30.580 / 30.299 ms (limit 60). First 60 s consumed-call counts were 3,602 for each main and each display-off control, a 0% difference against the 5% limit. Legacy windows reached at least 29.99 displayed frames/s and both rounds returned to preview.
- Initial and repaired main process peak/end resident KiB 242100/235844 and 242368/234036, threads 21/20, file descriptors 56/52. Sampled CPU use averaged 1.38 and 1.39 cores. Original-camera recording finished for all rounds with no logged drops or encoder/write count discrepancy.
- All 46 post-OFF bags were deserialized, including all splits. Every session completed as `user_off` with ON then OFF, both IMUs, no LOS topic, no offered image, no middleware loss or queue drop, one empty invalid final box and no frame after the OFF stamp. Minimum gimbal/body counts were 99/99 and 95/95 in the main runs. Standalone diagnostic events were ordered by monotonic time. Each frame had the matching capture stamp, a nonzero update ID and completed publication. Every round ended with exactly one matched control start/end and no later old-round publication. The next round started after that control. No valid target appeared on the live bench.

The production release remained `/opt/drone_tracker/releases/bundle-20261208T123552Z-21276`. A systemd supervisor stopped the tracker and diagnostic worker for exclusive display ownership and restarted both on exit. Before/after service state, symlink, config, models, node, driver and runtime comparisons matched. Tracker and diagnostics returned active/enabled with PIDs 10720/10715, zero restarts. The separate `drone-interceptor.service` stayed active/enabled at PID 1496. LightDM stayed inactive/indirect. The original tracker again held sole DRM master (thread 10764) and logged 60 preview submissions on round 0. Both temporary units were inactive. All three staging trees were removed and absence checked. Development services stayed inactive.

A read-only ROS graph query after restoration found the original deployment still published LOS with no discovered subscriber. `custom_link_bridge` and `interceptor_node_relative_imm_ukf` subscribed to the box. This snapshot cannot identify offline consumers. No production protocol switch was made.

## Matched replay

On `firefly1` (ROC-RK3576-PC-EXT, Ubuntu 22.04.5 aarch64, 6.1.141-rt52, GCC 11.4, CMake 3.22.1, 7.7 GiB RAM, no swap, 51 GiB overlay with 14 GiB free, same RKNN runtime and driver), the inputs were the six [hashed fixtures](evidence/verify4-inputs.sha256) under `/home/firefly/pc261211/out/fixtures`. The model directory `/home/firefly/tracking-pipeline-comparison-20261211/models` provided the same three NanoTrack hashes as production and `balloon_yolov8n_indoor_finetune_20261210_mixed_int8_fp16.rknn`, SHA-256 `38f7cd701b89d2f826b0656647ec3c6c3571ccd1e31789365ad0a7ced3d59a93`.

The clean HEAD replay hash was `6133911633172cc6119116153e22e8aa734fa2b5425864ba206758aab20873bc`. The initial candidate was `139dcf301c83da19cb21e8654921a6fdc25dda9884a0c4b60aaec9bd04bb2867`. Both ran every clip with DCF disabled and enabled, 60 fps, YOLO interval 4, confidence 0.5, suppression threshold 0.45, jump limit 150 px, center noise settings 4 and 50000. Legacy parameters were fx/fy 1333.3, center 960/600, size noise 4 and 1000 and history 60. The fixed parser executable `29493fbcf464078c4563b8ab1730c2cf2712209a1356226d4234d1be5166f061` then processed the old 1535 DCF-off configuration with only the output directory changed. All 866 frame index and timing triples matched HEAD.

[All 24 sequential results](evidence/verify4-replay.csv) use the old `realtime_*` and new `prediction_*` columns because the sequential clock sets processing time equal to capture time. Each row reached EOF at the expected frame index and rounded timestamp. This comparison describes boxes, not interchangeable ROS protocols. Mean center error uses valid tracking outputs with visible labels. Hits require intersection over union (overlap area divided by union area) of at least 0.5. The denominator includes every visible label, including missed outputs.

- On 1536 there were four returns from missing labels, three recovered per run and one with no hit before the visible interval ended. Median time to a hit changed from 283.33 to 150 ms with DCF off and from 316.67 to 400 ms with it on.
- The false-jump proxy counts consecutive valid centers moving more than 150 px while the label moves at most 150 px and overlap drops below 0.5. On 1613-01 both versions had two such misses per mode. The candidate had none on the other clips. Detector jump log counts are separate. On 1636 target width varied from 15 to 154 px and labels reached the edge. With DCF on, hits rose from 119 to 168 of 1,413, still far below 1,373 with DCF off. The results do not establish a general DCF advantage.
- Attitude sidecars show rapid orientation changes. Six-sample differences over 80–120 ms reached about 97 degrees/s on 1547 and 398 degrees/s on 1613-01. These are quaternion-derived indicators, not calibrated turn labels. Sequential replay did not feed attitude to the predictor.
- Timed replay used a copy of 1613-01 without the attitude file or manifest entry, schema 2, original timestamps, predecoded frames, queue 4 and 50 ms lateness/clock limits. Native preparation verified the pixel hashes of all 601 frames. Initial read/enqueued/rejected was 601/601/0. Both repaired modes completed normally at 601/600/1. Completed frame publications were 593, 592 and 590 with 523, 529 and 521 valid respectively. In each trace 123 of 126 detector requests attempted a crop and 14 proceeded to full-frame fallback, grouped by request and stage (`src/hybrid_tracker/yolo_detector.cpp:323-340`). No per-request fallback counts are inferred from the sequential CSV.

## Command and status record

All commands refer to the selected worktree. The scratch directory was Git-ignored. The host was macOS ARM64. Linux ARM64 Ubuntu 22.04, ROS Humble and GCC 11.4 ran in the existing `drone-tracker-rk3576:humble-arm64-rknn2.3.2` image, ID `620524fe768a8c7664a24c40504c86dfea35538d53b2da63b6dbf4cc4849293d`. CMake resolved RKNN, RGA and MPP without Jetson CUDA, TensorRT or VPI discovery. There were no pulls, image builds or context changes.

~~~sh
export DOCKER_CONTEXT=colima-ros2-arm64
export A=.docker-artifacts/verify4-20261218-c819
export Q=/Users/mazhehua/projects/nickluo/quadrotor_msgs
openspec list --json
openspec status --change replace-rotation-kalman-filter --json
openspec instructions apply --change replace-rotation-kalman-filter --json
openspec validate replace-rotation-kalman-filter --strict
git diff --check
./build.sh --backend arm64 --test --quadrotor-msgs "$Q" --artifacts-dir "$PWD/$A" --jobs 8
~~~

OpenSpec and whitespace checks exited 0. The first build preflight exited 1 for an empty test-tool cache. `cp -R .docker-artifacts/tracking-regression "$A/"` reused the offline fixture tools. Initial, repair and final builds compiled and each returned **8** from CTest, 75/79. `recording_startup_inspect_tests`, `offline_generate_fixture` and `tracking_regression_python` could not invoke `ffmpeg` from PATH. `offline_core_tests` was not run because fixture generation failed.

The following focused command exited 0, 9/9 including fixture setup. The same container prefix and setup ran the scratch probe commands below.

~~~sh
docker --context colima-ros2-arm64 run --rm --pull=never --network none  -v "$PWD/$A:/out" -v "$PWD/$A/backends/arm64:/work/ros2_ws" -v "${PWD}:${PWD}:ro" -v "${Q}:${Q}:ro" drone-tracker-rk3576:humble-arm64-rknn2.3.2 bash -c 'source /opt/ros/humble/setup.bash; source /work/ros2_ws/install/local_setup.bash; export ROS_LOCALHOST_ONLY=1 ROS_DOMAIN_ID=163; cd /work/ros2_ws/build/drone_tracker;  ctest --output-on-failure -R "^(ros_video|ros_continuous_camera|target_observation|observation_output|recording_writer|recording_transport|diagnostic_tracker|recovery_regression)_tests$"'
python3 /out/probes.py
timeout 75 /out/probe
env EMPTY=1 timeout 12 /out/probe bad
env STALL=1 timeout 12 /out/probe bad
~~~

Probe build and normal execution exited 0. Deliberate negative cases exited 42 and 1 as required. Initial probes used `/out/probecompile.py` and `/out/negative.py`. Setup errors with the initial install mount and an absent per-package setup file were corrected by mounting the generated workspace and sourcing its local setup.

For standalone replay the source mount was `/src:ro` and `/out/base` was a clean `git archive HEAD` extraction. Each configure/build exited 0, the initial replay test passed and the repaired selection passed 4/4.

~~~sh
source /opt/ros/humble/setup.bash; set -e; for side in new old; do src=/src; if [ $side = old ]; then src=/out/base; fi; cmake -S $src/src/platform/rk3576 -B /out/$side -DCMAKE_BUILD_TYPE=Release && cmake --build /out/$side --target rk3576_tracker_replay replay_tests -j6; done; ctest --test-dir /out/new -R "^replay_tests$" --output-on-failure
docker --context colima-ros2-arm64 run --rm --pull=never --network none  -v "$PWD/$A:/out" -v "$PWD/$A/backends/arm64:/work/ros2_ws" -v "${PWD}:/src:ro" -v "${Q}:${Q}:ro" drone-tracker-rk3576:humble-arm64-rknn2.3.2 bash -c 'source /opt/ros/humble/setup.bash && cmake --build /out/new --target rk3576_tracker_replay replay_tests -j 6 && ctest --test-dir /out/new -R "^(replay_tests|tracker_replay_.*)$" --output-on-failure'
~~~

Local checks used conda base. The focused Python suite exited 0 (28/28). The broad macOS run exited 1 (4 failures, 4 errors, 5 skips) due to Linux affinity, procfs, subreaper and worker identification assumptions, macOS path canonicalization and unavailable video tail timing. The translated ARM64 compile database used the image headers and host LLVM. Initial unconfigured tidy returned 1 and Apple clangd returned 3 for unsupported tweaks. Explicit checks with Homebrew LLVM returned 0 for all six touched C++ translation units.

~~~sh
/opt/miniconda3/bin/python -B -m unittest discover -s tests/tracking_regression/tests -p 'test_*s.py'
/opt/miniconda3/bin/python -B -m unittest discover -s tests/tracking_regression/tests -p 'test_*.py'
/opt/miniconda3/bin/python "$A/lint2.py"
clang-tidy --checks=-*,bugprone-use-after-move,bugprone-branch-clone,bugprone-dangling-handle,bugprone-suspicious-semicolon -p "$A" "$file"
/opt/homebrew/opt/llvm/bin/clangd --tweaks=none --compile-commands-dir="$A" --check="$file"
~~~

On `firefly1` the working root was `/home/firefly/verify4-20261218-c819`. Run commands below show loop variables for side (old/new), case, mode and derived configuration name. The exact loops and preparation were retained locally in `$A/replays.sh`, `$A/timed.sh` and `$A/timed2.sh`. The 24 runs returned 0. The repaired legacy run and timing comparison returned 0. The three timed runs returned 0 after correcting a scratch manifest overwrite error (1). The supplemental checks used the board's existing FFmpeg 4.4.2. The first supplemental fixture command lost its leading character to stdin consumption (127), causing a missing-input core failure (1). Both passed when run with closed stdin and a fixture directory. Inspector and Python returned 0, all 108 Python cases passed.

~~~sh
source /opt/ros/humble/setup.bash
timeout -k 3 170 ./$side "$name.yaml"
timeout -k 3 170 ./fixed check.yaml
diff <(cut -d, -f1-3 20261117-1535-0-old/frames.csv) <(cut -d, -f1-3 20261117-1535-0-check/frames.csv)
# In each timed run directory, with its matching install and local diagnostic worker
source install/local_setup.bash
export ROS_DOMAIN_ID=167 ROS_LOCALHOST_ONLY=1
timeout -k 3 120 install/drone_tracker/lib/drone_tracker/rk3576_tracking_regression output/request.json
# From the development staging root
source post0/install/local_setup.bash
export ROS_DOMAIN_ID=168 ROS_LOCALHOST_ONLY=1
python3 inspect_test.py "$PWD/rk3576_recording_inspect"
python3 generate_fixture.py "$PWD/fixtures/gray.mkv" </dev/null
./offline_core_tests "$PWD/fixtures/gray.mkv"
DRONE_TRACKER_TEST_PROGRAM=$PWD/post0/install/drone_tracker/lib/drone_tracker/rk3576_tracking_regression timeout 30 python3 -m unittest discover -s tests/tracking_regression/tests -p 'test_*.py'
~~~

On production the staged roots were `/home/hzhy/verify4-20261218-c819` and the same path suffixed `-fixed`. The following records the probe and the commands inside the guarded supervisor. The outer unit ran `systemd-run --unit=verify4-master-c819 --collect --wait /bin/bash -c 'bash .../master.sh >.../master.log 2>&1'` with each ellipsis expanded to its staging path. Each supervisor, each individual workload, all readback and inspection commands, and the final state comparison exited 0. Inactive display manager and inactive temporary units were expected. Each workload used a 173 s systemd limit with 5 s shutdown grace. The supervisor itself includes all three separate workloads and restoration.

~~~sh
hostname; id; cat /proc/device-tree/model; echo; cat /etc/os-release; uname -a; gcc --version | head -1; cmake --version | head -1; free -h; df -h / /tmp /var/lib/drone_tracker; lsblk; cat /sys/devices/system/cpu/online; systemctl show -p Id -p ActiveState -p UnitFileState -p MainPID drone-tracker.service drone-tracker-diagnostics.service drone-interceptor.service lightdm.service display-manager.service; readlink -f /opt/drone_tracker/current; sudo -n sha256sum /opt/drone_tracker/models/*.rknn /opt/drone_tracker/config/* /opt/drone_tracker/models/*/*.rknn /opt/drone_tracker/current/lib/drone_tracker/drone_tracker_node; ls -l /dev/{dri/*,video22,media2,rga,mpp_service}; cat /sys/class/drm/*HDMI*/status; sudo -n cat /sys/kernel/debug/dri/0/clients /sys/kernel/debug/rknpu/version; ldconfig -p | grep rknn; l=$(readlink -f /usr/lib/librknnrt.so); echo "$l"; sha256sum "$l"; strings "$l" | grep -iE 'librknnrt version|`2\.3\.2' | head; v4l2-ctl --list-devices; media-ctl -d /dev/media2 -p
# Inside master.sh with EXIT restoration, for each argument set below
systemd-run --unit=verify4-c819 --wait --collect -p RuntimeMaxSec=173s -p TimeoutStopSec=5s -p KillMode=control-group /bin/bash "$PWD/run.sh" "$@"
# run.sh argument sets: camera.yaml main 20 1.5, legacy.yaml legacy 2 5, disabled.yaml disabled 1 64
source /opt/ros/humble/setup.bash
source install/local_setup.bash
export ROS_LOCALHOST_ONLY=1
python3 workload.py --binary "$PWD/install/drone_tracker/lib/drone_tracker/drone_tracker_node" --config "$PWD/$1" --output "$PWD/$2" --profile expanded --rounds "$3" --active-seconds "$4"
for x in main legacy disabled
do
  python3 readback.py "$x/bags" --output "$x/readback.json"
  python3 board_session_check.py "$x/bags" --output "$x/sessions.json"
  install/drone_tracker/lib/drone_tracker/rk3576_diagnostic_inspect "$x"/diagnostics/* --output "$x/export"
done
~~~

Local replay scoring and bag/diagnostic reconciliation both returned 0. The final tracked diff fingerprint was `016d95e179a86f3d278f9129838e3d8492f9412a2d219a896729cc4a22535552` before adding these untracked evidence files.

~~~sh
/opt/miniconda3/bin/python "$A/score.py" "$A/rep"
cd "$A"
/opt/miniconda3/bin/python an.py initial/{main,legacy,disabled} post/{main,legacy,disabled}
~~~

## Limits and disposition

- **Not applicable** — no renames, no missing planning context, no positive tests required for the removed behavior, no display latency for the display-off control, no successful initialization source to check in the target-free live runs, no reacquisition median for clips without a visible-label return. No spec synchronization, archive or production cutover was requested.
- **Not verified** — the pinned container's complete suite remains blocked by the PATH issue. The real ARM64 supplemental run is separate evidence. No native Jetson SDK or device was available. No physical panel capture, flight, real airborne IMU stream, successful live target outline or offline-consumer inventory was established. The bench checked HDMI through page-flip and telemetry evidence. The bags were read individually. Separate saved-video pixel membership of each first YOLO frame was not tested, so this does not certify the broader startup-recording protocol.
- **Not verified** — no independent physical turn labels, formal paired-versus-standalone equivalence, full per-clip detector-stage history or second full sequential matrix after the parser-only replay repair. The legacy file rerun and two repaired timed runs exercised the changed paths. One source rejection in each repaired timed run prevents a lossless-supply claim. The observed DCF trade-offs warrant review before flight use.
- No unresolved actionable warning or critical blocker remains for this step. The two suggestions remain open. The historical 2930f554 build is not used for current-source acceptance.

## Files changed in step 4

- `docs/operations/RK3576_SESSION_RECORDING.md`
- `docs/testing/tracking-regression/metrics.md`
- `openspec/changes/replace-rotation-kalman-filter/board-validation-20261217.md`
- `openspec/changes/replace-rotation-kalman-filter/evidence/verify4-final-rounds.csv`
- `openspec/changes/replace-rotation-kalman-filter/evidence/verify4-initial-rounds.csv`
- `openspec/changes/replace-rotation-kalman-filter/evidence/verify4-inputs.sha256`
- `openspec/changes/replace-rotation-kalman-filter/evidence/verify4-replay.csv`
- `openspec/changes/replace-rotation-kalman-filter/verification-20261218.md`
- `src/bag_session.h`
- `src/diagnostics/README.md`
- `src/drone_tracker_node.cpp`
- `src/platform/README.md`
- `src/recording/tests/writer_test.cpp`
- `src/replay/replay_config.cpp`
- `src/replay/tests/replay_test.cpp`
- `src/target_observation.h`
- `src/tests/ros_video_test.cpp`
- `src/tests/target_observation_test.cpp`
- `tests/tracking_regression/metrics.py`
- `tests/tracking_regression/tests/test_observations.py`
- `tests/tracking_regression/tests/test_tracking_scores.py`
- `tests/tracking_regression/tracking_scores.py`
