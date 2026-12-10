# Verification

## Scope and identities

Source base: `6d2863f37ef93c5fa2743176a0112234d137db60`, branch `rk3576`, with the added viewing scripts and documentation uncommitted. The existing modification to `parameters/rk3576_sc233hgs_production_params.yaml` was preserved. Actual validation platform: ARM64 macOS host, using the conda base Python interpreter. This helper performs no inference and uses no model or recording input.

No ADB board is currently attached. `adb devices -l` exited 0 with an empty list. Live capture, actual encoder availability, board-side service restoration, heartbeat loss on real hardware, and board identity/Runtime/device checks for this saved version were not run. Earlier temporary viewers in this chat do not constitute validation of the saved launcher.

## Commands and results

- `python -m unittest discover -s scripts/tests -p test_camera_focus_viewer.py -v`: exit 0, nine tests. Integration cases use temporary executable doubles for ADB and video commands.
- `bash -n scripts/lib/camera_focus_board.sh`: exit 0.
- `./scripts/camera_focus_viewer.py --help`: exit 0.
- `./scripts/camera_focus_viewer.py`: expected exit 1 with no ready device; no board mutation or forwarding.
- `openspec validate save-adb-camera-focus-viewer --strict`: exit 0.
- `git diff --check`: exit 0.
- New documentation links checked against local targets: all resolve.

## Artifact review

- [Proposal](proposal.md): the executable is saved in `scripts/camera_focus_viewer.py`, with its board helper in `scripts/lib/camera_focus_board.sh`. There are no workstation paths or device serial constants in production code. No production build or tracker code changed.
- [Design](design.md): ownership remains split between local video children/forwarding and board capture/service restoration. The board helper holds a session lock, bounds encoder termination, and observes heartbeat EOF/timeouts. Startup errors pass through restoration traps. Host cleanup closes the board connection even if stopping the local child fails.
- [Specification](specs/rk3576-camera-focus-viewer/spec.md): selection tests cover no device, multiple devices, offline/unauthorized exclusion, and explicit serials. Host session tests cover successful cleanup, preflight failure, occupied forwarding port, decoder/viewer failure, restoration-error propagation, missing dependencies, and termination signals. Board preflight, initially inactive tracker preservation, actual 30-frame decoding, and the hardware pipeline were reviewed in code but remain unverified on a board for this version.
- [Tasks](tasks.md): the requested saved tool, local checks, documentation, and implementation review are complete. Live acceptance remains an explicit follow-up; no specifications were synchronized or archived.

## Board follow-up

Connect a supported board and retain its identity, deployment state, camera topology, device permissions, and independently resolved system RKNN Runtime version/hash according to `AGENTS.md` and `deployment/README.md`. Run `./scripts/camera_focus_viewer.py SERIAL`, inspect the real image, then close FFplay. Confirm that the camera process exits, the previously running tracker returns to active state, and the session's forwarding entry disappears. Repeat with an initially inactive tracker and verify it stays inactive. Keep the logs printed by the command with those observations.

## Follow-up checks on 2026-12-10

The source base was `6d2863f37ef93c5fa2743176a0112234d137db60` on `rk3576` with the verify-fix edits in the working tree. The checks ran on ARM64 macOS with conda base Python 3.10.15 and FFmpeg 9.0.2. The video input was generated H.264 test data. No model or recorded camera input was used.

- `python -m unittest discover -s scripts/tests -p test_camera_focus_viewer.py -v` exited 0 with 16 tests. Host doubles exercised forwarding during interruption and repeat uploads. The board helper ran with command doubles to check unsupported topology, missing dependencies, encoder startup failure, inactive tracker preservation, and the actual Bash heartbeat timeout.
- The launcher ran its FFmpeg probe over local TCP with synthetic H.264 clips. It rejected a short clip, a wrong-size clip, and a clip that changed size midstream with exit 1 before invoking the FFplay double. A native 1920×1200 clip with 35 frames passed the 30-frame probe and invoked the FFplay double with exit 0.
- `bash -n scripts/lib/camera_focus_board.sh`, `./scripts/camera_focus_viewer.py --help`, `openspec validate save-adb-camera-focus-viewer --strict`, `git diff --check`, and `git diff --cached --check` each exited 0.
- `adb devices -l` exited 0 with no connected devices. The launcher exited 1 when run without a device. Live camera capture, FFplay display, ADB forwarding, tracker restoration on hardware, and production board identity and device checks remain pending.
