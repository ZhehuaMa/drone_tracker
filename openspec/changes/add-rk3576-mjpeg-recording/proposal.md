## Why

Fast motion can leave trails in the stored H.264 stream. Independent JPEG images allow frame inspection without dependencies on earlier frames. Exposure blur can still occur.

## What Changes

- **BREAKING** Enabled camera recordings default to hardware MJPEG in fragmented MOV. Select h264 at startup to retain MPEG-TS output.
- Expose JPEG quality, default 90. Preserve frame identity, timing, storage safeguards and replay.
- Compare both modes under the same live workload over matching short intervals.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `rk3576-camera-recording` supports two hardware codecs and independent recovery of their segments.

## Impact

Changes affect RK3576 camera configuration, the recording worker, inspection, replay tests and documentation. Consumers assuming .ts files must select H.264 or handle .mov. Larger frames may shorten recording time.
