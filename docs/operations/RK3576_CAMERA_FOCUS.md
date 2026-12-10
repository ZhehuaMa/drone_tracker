# Camera focus viewer over ADB

[Project overview](../../README.md) · [Documentation index](../README.md)

Run this host-side tool to see the live SC233HGS image while adjusting the lens
focus by hand. It displays the full 1920×1200 image through FFplay. It does not
calculate focal length, principal point, or lens distortion coefficients.

## Requirements

- On the host: Python 3.8 or later, `adb`, `ffmpeg`, and `ffplay`, available on `PATH`.
  On macOS, Homebrew packages `android-platform-tools` and `ffmpeg` provide these tools.
  On Debian/Ubuntu, the packages are `adb` and `ffmpeg`. A graphical desktop is needed
  for FFplay. No Python packages, Docker build, or ROS installation on the host is needed.
- On the board: a root ADB shell on `HZ-RK3576_WuKong Board`, the SC233HGS sensor,
  and its existing camera drivers. The supported path is `/dev/media0` for sensor
  discovery and `/dev/media2` ISP selfpath `/dev/video23`. The ISP is the board's
  image processor. Its output must already be NV12 at 1920×1200 with full-frame crop.
- Board commands include Bash, `systemctl`, `fuser`, `ss`, `v4l2-ctl`, `media-ctl`,
  `flock`, `timeout`, `gst-inspect-1.0`, and `gst-launch-1.0`. GStreamer needs
  the `v4l2src`, `queue`, `mpph264enc`, `h264parse`, and `tcpserversink` elements.
  Keep the camera engine service running.

## Launch

Connect one board over USB. From the repository root, run:

```bash
./scripts/camera_focus_viewer.py
```

The launcher selects the sole ready device shown by `adb devices`. When multiple
boards are attached, pass the intended serial number:

```bash
./scripts/camera_focus_viewer.py SERIAL
```

Use `--port 15601` if host port 15600 is occupied. Use `--help` for usage. The
script can also be invoked with `python3 scripts/camera_focus_viewer.py`.

Each launch uploads a fresh board helper, so no previous board setup or temporary
script path is needed. The launcher checks the board and camera before pausing
`drone-tracker.service`. It streams H.264 at 24 Mbps and 60 fps from board loopback
port 5600 through the selected host port. It decodes 30 frames before opening
FFplay. There is no scaling stage, but the video is compressed.

Press **Q**, close the viewer, or press **Ctrl+C** in the launching terminal to
stop the session. During startup the current ADB command can take up to 25
seconds to complete before cleanup begins. Cleanup releases the camera, restarts
the tracker if it was previously running, and removes the session's ADB forwarding
entry. An initially inactive tracker stays inactive. Boot-enable settings,
model files, installed camera parameters, and other service states are preserved.

## Logs and recovery

The command prints a new `camera-focus-*` log directory in the host temporary
directory. `setup.log` contains setup command results; `board.log` contains capture
and tracker restoration output; `decode.log` and `viewer.log` contain video-tool
output. These logs survive command exit but may be removed by OS temporary-file
cleanup. Copy them elsewhere when retaining validation evidence.

The host sends a heartbeat every two seconds. This is a short keepalive message.
The board exits preview after 12 seconds without one and attempts tracker
restoration. Encoder shutdown has a five-second budget; service start/stop has a
15-second budget. USB disconnection or board power loss can prevent confirmation.

After reconnecting, inspect the state before recovery:

```bash
adb -s SERIAL shell 'systemctl is-active drone-tracker.service; fuser /dev/video22 /dev/video23'
adb -s SERIAL forward --list
```

If preview has ended and the tracker was running before the session, restore it:

```bash
adb -s SERIAL shell 'systemctl start drone-tracker.service'
```

If the session could not remove its forwarding entry, remove its selected host
port only after checking that it belongs to this preview:

```bash
adb -s SERIAL forward --remove tcp:15600
```

Unsupported topology and occupied ports fail explicitly. Do not modify camera
format or stop unrelated camera users merely to bypass these checks. For a new
board layout, first inspect the [camera guide](../../src/platform/README.md#camera-sources-and-configuration).
