# Offline implementation validation — 2026-12-15

This report covers implementation of [the proposal](./proposal.md),
[the design](./design.md), both capability specifications, and [the task list](./tasks.md).
The implementation uses the production ROS node and platform factory. It does not
change files or interfaces under `tests/tracking_regression/`.
EOF means the end of the verified input clip.

## Source and retained evidence

The source base is `a5c3e4581b9add7537ee49be0ff4ae39ddbcc698` on `rk3576`.
Implementation changes were uncommitted during these checks. Program hashes in
each saved `run.json` distinguish the intermediate executables. The final source
snapshot, patch, binary copies, configuration, raw runs, reports, command logs,
input/model identities, and board inventory are retained outside disposable caches:

`/home/mzh/nickluo/offline-validation-20261215/`

Build artifacts use `/home/mzh/nickluo/offline-build-20261215/backends/amd64/`.
The tracker installation is its `install/drone_tracker/` prefix. The board staging
root is `/home/firefly/offline-validation-20261215/`; it is an isolated test
installation, not a production service upgrade.

The host is x86_64 Linux. The supported amd64 Docker image is
`sha256:025d0aa88983b0646a1b7a4d25cbc13dc96a6206e0148475bbfd5fad15057421`.
It cross-compiles genuine ARM64 binaries. QEMU execution in this image is
identified separately from the native board checks below.

## Build and focused checks

The supported build command was:

```bash
./build.sh --artifacts-dir /home/mzh/nickluo/offline-build-20261215 --jobs 6
```

It passed with exit 0 and verified the installed executable as ARM aarch64 ELF.
The first attempt with the existing default cache failed before compilation
because its historical logical source path differed from the current physical
path. That cache was preserved; the dedicated artifact root avoids the mismatch.

The initial complete test command added `--test`. It ran 78 CTests: 77 passed and
the new Offline core test exposed an incorrect OpenCV allocation constructor.
That failure was fixed with `cv::Mat::create`, explicit storage validation, and
negative cache tests. All existing Online, transport, platform, diagnostics,
recording, and regression checks passed in that run. The regression source files
remain unchanged. Subsequent checks use the same supported backend helper with
`DRONE_TEST_REGEX='offline_|^diagnostic_tests$'`; the final result is retained in
`final-sdk-tests.log`. This avoids rerunning unrelated passed tests after each
focused correction.
The final SDK subset passed all five targets with exit 0. It also reran the
supported native operating-system memory-limit check successfully. The final
node SHA-256 is `61a95dfae37bab913f1afd78b656473e4d4f512306ffa438a2dd5185862672be`;
its diagnostic worker SHA-256 is
`c6751842a88360d91ce74f821121a10c18822180c587556869c871d3ed8b4f19`.

The focused targets are:

- `offline_core_tests`: strict configuration, dormant Online inputs, duplicate
  and normalized keys, launch overlays, types/paths/destinations/clock conflicts,
  checked timestamp arithmetic and microsecond collisions, exact lossless
  luminance, nonzero/irregular presentation times, unsupported/missing/duplicate
  times and changing dimensions, source mutation, tail allocation failure,
  independent supply during a 388 ms blocked consumer, queue rejection, retained
  frames/read views, parked cancellation, repeated stop, complete output readback,
  failed-attempt/image payloads, overflow, and controlled open/write/flush/close failures.
- `offline_input_transport_tests`: actual SQLite3 and split-bag preparation,
  typed IMU/Odometry/Header fields, malformed timestamps, required initial samples
  without future priming, real production subscription acknowledgment, unchanged
  IMU payloads, normal ROS ON/OFF controls across rounds, late auxiliary callbacks,
  readiness, and conflicting publisher rejection. This executable also passed
  natively on the selected board with exit 0.
- `offline_evaluator_tests`: 15 deterministic Python tests. They exercise
  80/70/60 ms latency, call durations crossing a window, 24/22/2 catch-up counts,
  replaced unstarted requests, failed publication calls, empty versus incomplete
  evidence, exact frame identities, CRC corruption checks/partial tails, duplicate/missing event
  identities, relocation without original model/media paths, read-only input
  protection, deterministic reports, protected destinations, and rejected
  cross-run/model-override arguments. Geometry checks cover one-pixel and floating
  boxes, inclusive IoU cutoffs, 100/80/60 denominators, absence, gaps/cuts/visibility,
  size/aspect interpolation, no extrapolation, and delayed reference-time scoring.
- `diagnostic_tests`: existing protocol-version/handshake rejection, unavailable
  service, producer loss, storage damage/failure, finite draining, and process
  lifetime controls. These tests were rerun after adding the optional owned-worker
  lifetime argument.

The host command `/home/mzh/miniconda3/bin/python -B -m unittest discover -s
tools/offline/tests -v` passed all 15 tests with exit 0. The evaluator uses standard
Python for JSON analysis. YAML analysis additionally requires PyYAML. Native board
test orchestration uses the board's ROS-compatible system Python.

No configured clang-tidy or clangd executable was available on the host or in the
pinned compiler image. Those checks were not run. C++ compilation, focused
runtime tests, and whitespace checks provide the available validation; they do not
substitute for an unavailable language-server or static-analysis check.

## Selected board and runtime

The selected `ssh firefly` target resolves to `192.168.77.215`. Its identity is
Firefly ROC-RK3576-PC-EXT Linux HDMI, Ubuntu 22.04.5 ARM64, kernel
`6.1.141-rt52`, and GCC 11.4.0. It has approximately 7.7 GiB RAM, no swap, and
18 GiB available root storage at preflight. `board-inventory.json` retains exact
serial, memory/storage, devices, permissions, services, commands and exit statuses.
No production tracker release was active. NPU access succeeded as the ordinary
test user; display devices were inventoried but remain inactive in Offline.

Independent library inspection resolved system `librknnrt.so` to
`/usr/lib/librknnrt.so`. Its embedded version is
`2.3.2 (429f97ae6b@2025-04-09T09:09:27)`. Its SHA-256 is
`d31fc19c85b85f6091b2bd0f6af9d962d5264a4e410bfb536402ec92bac738e8`,
equal to the baseline pinned in `dockerfiles/Dockerfile.rk3576-humble-amd64`.
The independently read RKNPU driver is `v0.9.8`. The shared-library check did not
use the `rknn_server` service version. No system Runtime was replaced.

This is development-board validation. It does not establish acceptance on the
different HZ-RK3576 production board, camera/HDMI operation, or flight behavior.

## Native runner and independent evaluation

All real-model checks use the 1613 recording and its actual recorded gimbal data.
The source video has 1,065 frames at 1920 by 1200 and SHA-256
`9d4f4571449ba69176aef1d7798b2f6e9780b7afbff2707f69ea64f99d7d0382`.
The immutable cache contains 2,453,760,000 luminance bytes. The explicit S0 is
`1794903207585505000` ns, the original source-time origin from the first recorded-frame sidecar. Original PTS,
separate bag indexing times, rebased header times, and M0/E0 mapping are retained.
The gimbal bag SHA-256 is
`60ee145b4f5470f3dc63338fd20aa209ab52d22a0a72d76fdb478e02d893ff63`.
The 1,065 human-label rows have SHA-256
`7639e6518eb4f1504d44ba07a83ecd67a7a5f70d721dc95b96d6d3a4a14e935a`.
Historical tracker overlays were not used as ground truth.

Shared model contents are:

| Role | File | SHA-256 |
|---|---|---|
| Detector | `balloon_best_zoo6_int8_fp16_cls.rknn` | `002b1b0a5e7476a5cc62f495997f05d2550e44697fb89c8d48913fb1ee5e06f7` |
| Template backbone | `template_backbone.rknn` | `622f36f606a51d4fa6514856fefb1afea79218d45d2af4f3c3ced84ce3c52ca2` |
| Search backbone | `search_backbone.rknn` | `9ca8cc19dd0de798a3075c0f797ad4508362d9c297f9a1f04e784c34bfdc9f44` |
| Head | `head.rknn` | `2ffad600a875ab04332140a59248285bfa5c23b1cc3b32c6dbb9486165494889` |

The models remain external to Git. Every run snapshots its actual shared
parameters and hashes. These are validation settings, not the final six-clip
analysis requested as a later job.

| Retained case | Actual process status | Evidence result |
|---|---:|---|
| `run-final-smoke` | 0 | Final executable: complete EOF, 18,052 raw events and 2,115 outputs; independent evaluator 0 with zero integrity issues |
| `run-basic3` | 0 | Complete EOF, 17,862 raw events and 2,113 outputs; independent evaluator 0 with zero integrity issues |
| `run-prediction` | 0 | Complete, 18,029 events and 2,117 outputs; evaluator 0; all observations used capture-time fallback despite prediction being enabled |
| `run-prediction-slow` | 0 | Complete under explicit `taskset -c 0`; 8,679 events and 1,023 outputs; evaluator 0; 164 actual predictions, 163 interpolated and one outside supported label range |
| `run-cancel` | 130 | Handled SIGINT, state cancelled, complete false, original interruption reason, 116 offered outputs all written/read back, closed diagnostics, child wait status 0 |
| `run-model-failure2` | 1 | Complete cache but missing model prevents playback; no timed supply; incomplete completion retains the model error; empty output bag closes and owned worker exits |
| `run-killed` | -9 | Explicit SIGKILL after release; no completion record fabricated; private diagnostic worker exits after owner death |
| `run-diagnostic-finalization-failure2` | 1 | Owned worker deliberately killed after EOF; bounded finish reports failure, completion is incomplete, child wait status is 9, and all 2,117 output attempts still close/read back |

The constrained prediction run contains one actual detector execution spanning
the verified EOF boundary. `eof-in-flight.json` retains its exact diagnostic
identity and end event. The runner joined that access without adding a dummy frame.
The first finalization-failure test harness failed to locate the child and injected
no fault; its assertion failed. The corrected directory-bound lookup identified
only this run's owned worker. That retry exercised the prescribed failure and
passed its assertions. Neither control failure is counted as a passing fault test.

The first successful runner case exposed a nested initial-replay JSON row during
independent evaluation. The writer and row validation were fixed. That original
run was preserved and replaced by a new run. An early report made while a copy was
still in progress is also retained as incomplete; `evaluation-basic3-closed` is
the authoritative closed-copy report. Failed setup/startup cases are not counted
as successful acceptance.

The constrained prediction workload tests prediction evidence, not performance
equivalence with the ordinary workload. Its supply lateness and diagnostic write
backlog remain recorded; all required evidence synchronized at finalization.
The evaluator neither compares these runs nor produces a cross-run verdict.

Native invocation uses retained `board-run.sh CONFIG.yaml`. It sources board ROS,
adds the actual generated `quadrotor_msgs/lib` and package prefixes, and executes
the isolated staged node. `board-signal-test.py CONFIG interrupt|kill` drives the
explicit signal checks. Host evaluation uses:

```bash
/home/mzh/miniconda3/bin/python -B tools/offline/evaluate.py RUN \
  --output NEW_EVALUATION --analysis analysis-basic.json
```

All read-only evaluators run on the host without NPU or model access. The model
failure and missing-completion cases produce incomplete reports with unavailable
authoritative metrics. The successful label evaluations preserve both accuracy
populations and the policy-1 width/height interpolation evidence.

## Review outcome and limits

The implementation retains production model/algorithm authority and typed ROS
input transport. Preparation precedes model release and playback. Source,
publication, recorder and diagnostic ownership follow the documented shutdown
order. Optional source-capture hooks preserve independent topic outcomes. No
synthetic tail frame, skipped output, or predicted box is introduced.

Portable tests exercise faults deterministically. They do not prove every
possible OS/storage/device failure. Physical camera capture, HDMI display,
production-board deployment, and flight acceptance are outside this Offline
feature and were not run. Full Jetson hardware compilation/execution was not
available; the existing platform-boundary/configuration checks passed. The final
OpenSpec strict validation and changed-file whitespace check both exit 0.
