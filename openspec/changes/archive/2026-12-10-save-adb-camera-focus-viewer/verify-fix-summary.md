# Verify-fix summary

## 2026-12-10

- Change: `save-adb-camera-focus-viewer`
- Status: complete
- Steps completed: 2
- Latest verification counts: 0 CRITICAL, 0 WARNING, 0 SUGGESTION

### Step 1 verification

**Counts:** 0 CRITICAL, 4 WARNING, 0 SUGGESTION. All four tasks were marked complete and had implementation evidence. All four requirements in the [delta specification](./specs/rk3576-camera-focus-viewer/spec.md) mapped to the launcher, board helper, or guide.

1. The decode check accepted a short stream with the required dimensions after a successful FFmpeg exit. A synthetic H.264 stream reproduced the early end of stream. See `scripts/camera_focus_viewer.py:93`.
2. An interrupt during forwarding setup could arrive before the launcher recorded ownership. Terminal interrupts also reached child processes in the same process group. See `scripts/camera_focus_viewer.py:68` and `scripts/camera_focus_viewer.py:182`.
3. Board preflight checked for an ISP entity and device node anywhere in the topology listing. It also omitted two required GStreamer elements. See `scripts/lib/camera_focus_board.sh:17` and `scripts/lib/camera_focus_board.sh:26`.
4. Host command doubles simulated restoration without exercising the board helper's encoder failure, inactive tracker, or heartbeat-loss paths. See `scripts/tests/test_camera_focus_viewer.py:39`.

Baseline host tests and strict change validation exited 0. `adb devices -l` exited 0 and listed no device.

The launcher now checks for a completed 30-frame probe at the required dimensions. It records forwarding ownership before handling an interrupt and starts child processes in separate sessions. The board helper checks the exact media entity mapping, all required GStreamer elements, and that it can inspect the board port. Regression tests now execute the board helper with command doubles and cover cleanup and startup failures.

Changed `scripts/camera_focus_viewer.py`, `scripts/lib/camera_focus_board.sh`, `scripts/tests/test_camera_focus_viewer.py`, `docs/operations/RK3576_CAMERA_FOCUS.md`, and the [verification record](./verification.md). All 16 local tests and strict change validation exited 0. Real FFmpeg accepted the native-size synthetic input and rejected short, wrong-size, and mixed-size input. No apply blocker remains. A fresh verification is required for the repaired implementation.

### Step 2 verification

**Counts:** 0 CRITICAL, 0 WARNING, 0 SUGGESTION. A fresh verification mapped all four requirements and reviewed all scenarios against the implementation and local tests. All four tracked tasks and planning artifacts were complete. No implementation changes were needed.

The source base was `6d2863f37ef93c5fa2743176a0112234d137db60` with the repaired implementation in the worktree. On ARM64 macOS, conda base Python 3.10.15 ran all 16 targeted tests with exit 0. Bash syntax, launcher help, strict change validation, both Git whitespace checks, and `adb devices -l` exited 0. The device list was empty, and direct invocation rejected the missing device with exit 1. Tests used command doubles and synthetic video. The viewer uses no inference model.

### Outcome

The verify-fix loop completed after two steps. There are no unresolved findings or blockers. Live camera capture, ADB forwarding, FFplay display, and tracker restoration on an RK3576 board remain pending because no supported USB board was connected.
