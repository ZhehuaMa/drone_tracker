# Design

## Context

The HDMI probe can show one moving test box today. Its background comes from memory, so it cannot show the live scene under outdoor lighting. Camera mode will give the same on-screen display (OSD) renderer a live background.

The probe currently creates a display window for each requested opening. It sends images and a synthetic box to `osd::OsdPresenter`, which hands the combined result to the HDMI backend. The tracker service already uses RK3576 camera sources that return shared references to read-only frames.

## Goals / Non-Goals

**Goals**

- Reuse the deployed camera settings and the existing capture and display paths.
- Preserve the current generated-input command and the HDMI-only standalone build.
- Keep camera mode usable without the tracker service, models or recording.

**Non-Goals**

- Connecting the probe to live telemetry or target observations.
- Installing the probe as a production entry point or extending the production node interface.

## Decisions

### Require the deployed camera configuration with `--camera`

The optional flag takes an explicit YAML file, the text configuration format used by the tracker. It reads `drone_tracker_node.ros__parameters.video_source` and the capture settings under `mv_camera`. Use the same video device, sensor model, media device, sensor entity, buffer count, capture mode, trigger rate, dimensions and frame rate as the deployed node. The media device describes the board's capture pipeline, and the sensor entity identifies the sensor within that pipeline. Honor the existing native-size and transform constraints. Parse and validate camera settings before device access. Open the file read-only and keep recording disabled regardless of its contents.

An explicit file path reflects the board's actual wiring. Hard-coded device paths can become wrong when device numbering changes. The existing two duration and opening arguments retain their defaults and ranges. A typical production invocation is `osd_hdmi_probe 120 1 --camera /opt/drone_tracker/config/camera.yaml`.

### Reuse the camera libraries and the HDMI renderer

Link the probe to the existing RK3576 camera-source libraries in the full RK3576 build. Keep the camera code and its YAML parser out of the HDMI-only standalone build. The full platform factory also links the RKNN model runtime, which the probe does not need. Use the source class for the configured sensor directly. It retains the production camera validation and warm-up behavior. The existing HDMI backend retains its output mode and draws the box in both input modes.

### Give capture and display a bounded lifetime for each opening

1. Validate the command and any camera configuration. Acquire the display through its existing ownership checks, then start the configured camera. The operator stops services that own either device before launching the probe.
2. The camera source owns its capture thread and device buffers. The probe is the only consumer of its frame queue. Wait with a finite timeout so the probe can observe camera status, display errors and interrupt requests. Wait a bounded time for the first usable frame, then start the requested display interval.
3. Submit a shared read-only camera frame, its capture timestamp, and one box to the existing presentation path. Use the actual frame dimensions to keep the moving box inside the image. The display thread keeps a reference until it finishes reading the frame. The camera source already provides owned image pixels, so the probe does not map raw capture buffers or copy video for the overlay.
4. End input as the display interval expires. Keep the existing stopped-display check that freezes the last image and clears the box. Stop and release the camera and finish display shutdown before reopening either device. On a handled interrupt or failure, use the same resource cleanup and skip the final observation delay. Keep the signal handler limited to recording the stop request.

Opening both devices per window exercises release and reacquisition. Keeping the camera open across windows would hide camera reopening failures. The existing single pending display item bounds any frame retention when rendering falls behind capture.

## Risks / Trade-offs

- Device topology, access permissions and the configured format vary by board. Report existing camera and display diagnostics and fail visibly if the requested configuration cannot run.
- Display counters confirm that the backend presented frames. Assess outdoor readability by looking at the actual screen and record that check separately from command results.

## Migration Plan

The probe is a test executable from the RK3576 build. On a validation board, use the deployed camera configuration and release the devices before running it. After the probe exits, restore the tracker service to its prior state. Standard probe commands keep using the generated input.
