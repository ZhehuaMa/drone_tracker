## Context

The SC233HGS camera supplies unannotated NV12 (luminance and interleaved color planes) to a separate worker. Jetson stores video timestamps relative to Artist, the first capture time in microseconds. Existing RK3576 offline decoding already accepts both codecs.

## Goals / Non-Goals

Preserve the capture timeline and recovery guarantees. Leave sensor exposure, tracking, Jetson and ROS recording policy unchanged.

## Decisions

- Pass validated startup settings through the worker manifest. Rockchip MPP, the hardware media API, owns encoding. Verify JPEG quality readback and frame markers. Keep H.264 controls separate.
- Keep the existing bounded slots. The encoding thread copies into its device buffer before releasing a slot. Only the writer owns FFmpeg and files. Hold at most one extra JPEG for the next capture time to determine the fragment duration. Flush each fragment before recording its end offset. Finish the last sample on close and release resources on failure.
- Use a microsecond MOV clock with local zero and Artist per segment. For example, captures at 61000000 and 61019000 use Artist 61000000 and offsets 0 and 19000. Keep session offsets in the frame log. Leave TS on its 90 kHz clock.
- Inspect both suffixes and exercise offline decoding. Hardware tests use ADB, the board's USB shell, and service restarts. Match diagnostic capture identities and ROS source stamps separately from callback arrival times.

## Risks / Trade-offs

Compression size varies with scene detail. Compare disk writes, frame loss, latency, CPU, memory, accelerator load and service health under equivalent workloads. Investigate regressions before acceptance. Report unavailable signals. Keep disk limits and switch to h264 on restart for rollback.
