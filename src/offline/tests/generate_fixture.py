#!/usr/bin/env python3
"""Make a lossless luminance fixture with a nonzero original presentation origin."""
from pathlib import Path
import subprocess
import sys

path = Path(sys.argv[1])
path.parent.mkdir(parents=True, exist_ok=True)
pixels = b"".join(bytes([index]) * (64 * 48) for index in range(24))
subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pixel_format", "gray", "-video_size", "64x48",
                "-framerate", "60", "-i", "pipe:0", "-vf", "setpts=PTS+1/TB", "-c:v", "ffv1", str(path)],
               input=pixels, check=True)
for name, arguments in (("duplicate.mkv", ["-vf", "setpts=floor(N/2)/60/TB", "-vsync", "0", "-c:v", "ffv1"]),
                        ("unsupported.mp4", ["-pix_fmt", "yuv420p", "-c:v", "mpeg4"]),
                        ("missing.h264", ["-pix_fmt", "yuv420p", "-c:v", "libx264", "-f", "h264"])):
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pixel_format", "gray", "-video_size", "64x48",
                    "-framerate", "60", "-i", "pipe:0", *arguments, str(path.parent / name)], input=pixels, check=True)
# A missing capture leaves a real gap in the video clock.
subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", "color=size=64x48:rate=50",
                "-frames:v", "3", "-vf", "setpts=N*N", "-vsync", "0", "-threads", "1", "-c:v", "mjpeg",
                "-movflags", "empty_moov+frag_keyframe+default_base_moof", "-video_track_timescale", "1000000",
                "-metadata", "artist=123456", str(path.parent / "gap.mov")], check=True)
segments = []
for width in (64, 80):
    segment = path.parent / f"segment-{width}.ts"
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", f"color=size={width}x48:rate=60",
                    "-frames:v", "5", "-c:v", "libx264", "-x264-params", "keyint=1", "-f", "mpegts", str(segment)], check=True)
    segments.append(segment.read_bytes())
(path.parent / "changing.ts").write_bytes(b"".join(segments))
