# Application evidence for next-frame YOLO

## Retained Firefly comparison on 21 December 2026

[Task 3.3](tasks.md) uses the serial Firefly runs retained under
`/data/projects/nickluo/offline-compare-20261221` (interval 4) and
`/data/projects/nickluo/offline-interval2-20261221` (interval 2).
The table uses round 1 from the first series and round 3 from each series.
The baseline is `ef52d2ffec38db62738cb3b20e2aec1bf159962b`. The YOLO-only
reference is `58433700c82cff1104f6c004c6a7da7788197464`.
The working tree additionally guards source order, failed inference,
rejected submissions and cleanup. These historical timings cannot establish
performance of those edits, live camera latency or run-to-run variation.

For each selected directory, `run-status.tsv` records exit 0 for all six
runner, copy and evaluator steps. The inputs are the six 20261117 clips,
their frame maps, recorded messages, session metadata and labels.
All three `input-models.sha256` manifests have digest
`9b1b554ef7ca4ec91910fb3ac7679b55353eb8aa8ebba40002ae0ee16ebc39b8`.
The model set comprises `balloon_yolov8n_indoor_finetune_20261210_mixed_int8_fp16.rknn`,
`template_backbone.rknn`, `search_backbone.rknn` and `head.rknn`.

Each row comes from the corresponding `summary.csv`. Coverage counts
visible frames with valid boxes. Intersection over union (IoU) divides
the area shared by the reported and labeled boxes by their combined area.
Success percentages use all visible frames, so missing or invalid boxes
count as misses. False tracks count valid boxes while the target is absent.
Timing spans scheduled frame time to ROS publication return on
`/fpv/target_bbox`. The 95th percentile (p95) includes invalid publications
and excludes subscriber delivery. Skips produced no sample. All 6,245 frames
were supplied per run. No failed, duplicate or unmatched publications occurred.

| Build and interval | Clip | Coverage | False / absent | Skips | IoU ≥ .50 % | IoU ≥ .75 % | Samples | p95 ms |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| Base 4 | 1535 | 849/866 | 0/0 | 10 | 93.88 | 12.82 | 856 | 11.01 |
| Base 4 | 1536 | 626/675 | 179/288 | 26 | 72.89 | 2.37 | 937 | 11.52 |
| Base 4 | 1547 | 914/955 | 66/66 | 18 | 82.72 | 21.57 | 1003 | 11.30 |
| Base 4 | 1613 | 1054/1065 | 0/0 | 5 | 98.97 | 31.45 | 1060 | 10.99 |
| Base 4 | 1613-01 | 455/468 | 81/133 | 10 | 88.89 | 2.35 | 591 | 11.20 |
| Base 4 | 1636 | 1152/1413 | 80/316 | 203 | 6.44 | 1.06 | 1526 | 38.97 |
| Base 4 | pooled | 5050/5442 | 406/803 | 272 | 67.18 | 12.75 | 5973 | 15.56 |
| YOLO 4 | 1535 | 858/866 | 0/0 | 2 | 98.15 | 23.33 | 864 | 10.95 |
| YOLO 4 | 1536 | 637/675 | 29/288 | 13 | 81.63 | 2.52 | 950 | 11.01 |
| YOLO 4 | 1547 | 825/955 | 15/66 | 8 | 77.91 | 19.79 | 1013 | 11.03 |
| YOLO 4 | 1613 | 1056/1065 | 0/0 | 4 | 99.16 | 31.36 | 1061 | 10.95 |
| YOLO 4 | 1613-01 | 453/468 | 7/133 | 6 | 88.89 | 2.35 | 595 | 10.84 |
| YOLO 4 | 1636 | 1195/1413 | 26/316 | 162 | 9.84 | 0.85 | 1567 | 38.60 |
| YOLO 4 | pooled | 5024/5442 | 77/803 | 195 | 69.02 | 14.06 | 6050 | 14.96 |
| YOLO 2 | 1535 | 859/866 | 0/0 | 2 | 98.27 | 22.98 | 864 | 10.04 |
| YOLO 2 | 1536 | 638/675 | 16/288 | 6 | 84.44 | 2.96 | 957 | 10.45 |
| YOLO 2 | 1547 | 825/955 | 9/66 | 21 | 78.33 | 41.67 | 1000 | 11.63 |
| YOLO 2 | 1613 | 1056/1065 | 0/0 | 4 | 99.16 | 31.36 | 1061 | 10.32 |
| YOLO 2 | 1613-01 | 452/468 | 21/133 | 13 | 89.32 | 2.56 | 588 | 11.45 |
| YOLO 2 | 1636 | 1091/1413 | 45/316 | 240 | 8.85 | 1.13 | 1489 | 39.31 |
| YOLO 2 | pooled | 4921/5442 | 91/803 | 286 | 69.24 | 17.99 | 5959 | 30.69 |

### Regression review

On 1547 the interval-4 reference lost 89 visible boxes despite ten fewer
skips. In the evaluator's zero-based `frames.csv`, visible misses persisted
through frames 346–382 and 866–920. The longest baseline streak was 22 frames
at startup. Interval 2 still missed 858–904 and recovered no net coverage.
The reference also reduced false tracks from 66 to 15 at interval 4.

On 1636 the shorter interval accounted for 240 of 286 pooled skips,
78 more on that clip than at interval 4. Its p95 exceeded 39 ms while
every other clip stayed under 12 ms. Visible misses lasted at most six
consecutive frames in each run. Even at interval 4 only 139 of 1,413
visible frames passed the half-overlap threshold despite 1,195 valid
boxes. Poor localization and repeated short gaps both warrant attention.
These single runs cannot isolate the cause or set a pass threshold.

## Working tree and local checks

On 21 December 2026 the Linux x86_64 host applied selected source and test
changes from the YOLO-only reference above to the baseline. No experimental
OpenSpec files or immediate template reset are included. The message package
revision was `564ad85c03ea13121cbe7848ee4410e08c50b931`.
The Docker image was `drone-tracker-rk3576:humble-amd64-rknn2.3.2`,
ID `025d0aa88983b0646a1b7a4d25cbc13dc96a6206e0148475bbfd5fad15057421`.
Host evidence is retained in `~/next-frame-yolo-evidence/adopt-20261221`.
The source and parameter patch `adopt.patch` has SHA-256
`c64532f4fd2a0172a403728e6bf80ad9b73fbd7c3991fcf6ab05682ddd9e7327`.

The following native checks exited 0 with synthetic 100 × 80 grayscale
frames, mock model calls and controlled worker delays. All 10 tests passed.
The additional 20 detector runs included replacement during a round change.
Neither clang-tidy nor clangd was available on the host or in this image.

```sh
mkdir -p /tmp/adopt-native
docker run --rm --network none -v "$PWD:/src:ro" -v /tmp/adopt-native:/out \
  drone-tracker-rk3576:humble-amd64-rknn2.3.2 bash -ec '
  cmake -S /src/src/hybrid_tracker -B /out -DDRONE_TRACKER_PREPROCESS_TESTS_ONLY=ON
  cmake --build /out -j 10
  ctest --test-dir /out --output-on-failure
  ctest --test-dir /out -R preprocess_contract --repeat until-fail:20'
```

The first ARM64 run was stopped with exit 143 at `platform_contract_tests`.
That test holds an active model call while invoking `reset()`. Waiting for
the call inside reset caused a deadlock. Reset now remains nonblocking.
The detector checks the generation, which identifies the tracking round,
before carrying a miss forward. Explicit round finish and shutdown still
wait for active input access to end. The next build used the same command.

```sh
./build.sh --test --jobs 14 --quadrotor-msgs /home/mzh/nickluo/quadrotor_msgs
```

## Firefly live camera checks

The selected board was Firefly ROC-RK3576-PC-EXT `66d951ffcdd3c337`,
Ubuntu 22.04.5 LTS, ARM64 kernel 6.1.141-rt52, GCC 11.4.0, eight cores,
7.7 GiB RAM and 13 GiB free on the 51 GiB root volume.
`ssh -G firefly` resolved to `192.168.77.215`. The tracker service was
absent and inactive. The existing `/opt/drone_tracker/current` directory
contained only `lib`. Tests used a private install and left that path alone.

`media-ctl -p` identified the AR0234 path from `m00_b_mvcam 4-003b`
through the MIPI receiver to `/dev/video0` on `/dev/media0`.
Input was 1920 × 1200 grayscale, software triggered at 20 Hz.
The NPU at `27700000.npu` mapped to card1/renderD129 and display to
card0/renderD128 under `/dev/dri`. The cards, camera, media, subdevices
and RGA accelerator were root:video 0660. Render nodes were root:render
0660 with access control lists. The test account had write access to
card1, renderD129 and video0. HDMI was disconnected. Display, bags and
video recording were disabled for these camera checks.

The following read-only checks exited 0. The system runtime resolved to
`/usr/lib/librknnrt.so`. Its embedded version was 2.3.2
(`429f97ae6b@2025-04-09T09:09:27`) and SHA-256 was
`d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`.
Both match the SDK image and checksum in
`dockerfiles/Dockerfile.rk3576-humble-amd64` independently of the server service.

```sh
ssh -G firefly
ssh firefly 'uname -a; cat /etc/os-release; cat /proc/device-tree/serial-number; nproc; gcc -dumpfullversion; free -h; df -h /; media-ctl -p; ls -l /dev/dri/by-path /dev/dri/card* /dev/dri/render* /dev/video0 /dev/media0 /dev/v4l-subdev* /dev/rga'
ssh firefly 'ldconfig -p | grep rknn; readlink -f /lib/librknnrt.so; sha256sum /usr/lib/librknnrt.so; strings /usr/lib/librknnrt.so | grep "^librknnrt version"'
```

The candidate node SHA-256 was
`e40a7dc63dc45a9823d030778b2f338768bfd5a69a5fdfa8e396a0fe513293aa`.
All four model checksums matched the retained replay manifest. Both runs
used the AR0234 template, interval 4, detailed diagnostics, a local-only
ROS domain (196) and one ON/OFF cycle. The test scripts, resolved YAML,
node logs, raw records and inspector exports are in the host evidence
directory. Each script starts the diagnostic worker on CPU 6, runs the
node on CPUs 2, 4–7, publishes ON then OFF, stops the processes and exports
the event stream. The commands below ran on the board.

```sh
cd /home/firefly/adopt-next-frame-yolo-20261221
timeout 50 bash adopt-live.sh normal-final
timeout 50 bash stress.sh stress-final
```

Both scripts exited 0. A host check from the retained evidence directory,
`/home/mzh/miniconda3/bin/python stages.py normal-final stress-final`,
exited 0. It joined search stages to results by request ID and checked
the frame sequence and uniqueness.

- At the template confidence threshold of 0.5 the scene produced no
  qualifying detection. All 194 frames had one full-image search.
- A separate stress configuration lowered confidence to 0.000025 to
  exercise the live tracking path in this scene. Of 112 searches on
  distinct frames, 71 used a crop and 41 used the full image. All 36
  completed crop misses led to a full-image search on the very next frame.
  For example, 8 missed, 9 searched the full image, and 12 and 16 used crops.
  There were no tile stages. This tests control flow only. Real target
  accuracy and live recovery at normal confidence remain unmeasured.
- Each run consumed all 194 acquired frames with no camera queue drops,
  sequence gaps or dropped diagnostics. Each logged one more trigger
  command than frames, one round end, one run end and restored controls.
  Postflight found no video device owner and the service still inactive.

## Repeated concurrency checks

The installed ARM64 node was built from the final implementation. An
additional test case for a late crop miss across generations was compiled
in the same build container before running the detector CTest with
`cmake --build build/drone_tracker --target preprocess_contract_tests -j 4`
(exit 0). The retained `bash adopt-repeat.sh` invoked the ARM64 diagnostic
tracker executable five times through `/opt/qemu-arm64/bin/qemu-aarch64`
in that container (exit 0, five passes). Its output is `adopt-repeat2.log`.
These checks exercise unread-result races, source retention, single
result consumption, loss counters and historical template recovery.

After adding explicit cadence assertions and updating the detector test
message, the final focused rebuild and run also exited 0. The retained
`adopt-focused.sh` ran the detector contract once and the diagnostic
suite five times. The ARM64 node and implementation were unchanged.

```sh
cmake --build build/drone_tracker --target preprocess_contract_tests diagnostic_tracker_tests -j 4
bash /tmp/adopt-focused.sh
```

Both Online and Offline node construction resolved interval 4 by default
and 2 with an explicit override. The shared tracker offered all eight
acquisition frames. Without results it offered regular tracking requests
at multiples of the configured interval and timed out on update 61 or 31
with a loss limit of 5. The production camera and shared video templates
retain 4, the balloon template retains 3, and launch files supply no
interval override.

The second full build and test command exited 0. All 78 CTests passed
in 209.97 seconds, including the platform reset contract. The native
resource limit test also passed. The build log is `adopt-cross2.log`.
`git diff --check` and `openspec validate adopt-next-frame-yolo-fallback --strict`
exited 0. OpenSpec reported 12/12 tasks complete.
