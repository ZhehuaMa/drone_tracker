# Design

## Context

See [the proposal](proposal.md) for the persistence problem. The existing viewing session uses a Python host process, a Bash helper on the board, and FFplay. ADB (Android Debug Bridge) carries shell commands and forwards the video connection over USB.

## Goals / Non-Goals

Keep a manual host command usable across connected boards and board reboots. Keep the existing 1920×1200 SC233HGS image and 24 Mbps H.264 compression. Numerical lens calibration, other camera topologies, permanent deployment, and tracker changes are outside this work.

## Decisions

- Use a Python standard-library launcher and a bundled Bash helper. A shell-only launcher was considered, but Python makes subprocess deadlines, heartbeat delivery, and log handling clearer. Neither script is added to the production build.
- Find `adb`, `ffmpeg`, and `ffplay` through `PATH`. Fixed Homebrew paths were considered and rejected because they tie the saved command to one workstation.
- Upload a fresh helper into a unique board directory each run. Reusing historical `/tmp` paths fails after a reboot. A persistent board installation is unnecessary.
- Fix the supported topology to SC233HGS, `/dev/media2`, and `/dev/video23`. Reject unsupported identity/topology before stopping services. Automatic arbitrary-camera discovery would expand the authorized workflow.
- The board helper exclusively owns the capture and encoder child. It records whether the tracker was running, pauses it, starts preview, and restores it after cleanup. The host exclusively owns FFmpeg, FFplay, and the ADB forwarding entry it creates. A heartbeat is a short periodic message; its absence ends board capture even when the host disappears.
- Keep a bounded stop interval for the encoder and all host children. Report restoration failures through nonzero exit status and retained logs. Ignoring cleanup failures was rejected because it can hide a stopped tracker.

The sequence is: (1) validate dependencies and device identity; (2) upload helper and establish forwarding; (3) pause tracker and start capture; (4) verify 30 decoded frames and open FFplay; (5) close viewer, stop capture, restore tracker, and remove forwarding.

## Risks / Trade-offs

- USB loss or power loss can prevent host-side confirmation of restoration → retain board-side cleanup and explicitly document reconnect recovery.
- Compressed preview does not establish lens intrinsics or pixel-perfect image quality → label it as a manual focus aid.
- No board is connected for this repository change → exercise device selection, failure cleanup, and service-state preservation with local command doubles; report live validation as pending.

## Migration Plan

Run the launcher directly from the checkout after installing host tools. No build or installation is needed. Removing the added scripts and documentation rolls back this tooling addition.
