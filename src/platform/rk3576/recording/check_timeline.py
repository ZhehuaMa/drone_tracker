"""Verify a complete live comparison run with unthrottled observations and a 40 Hz IMU source."""

import argparse
from collections import Counter
from fractions import Fraction
import json
from pathlib import Path
import sqlite3
import struct
import subprocess


def require(condition, message):
    if not condition:
        raise ValueError(message)


def captures(session):
    """Return exact capture times and the largest container rounding error in microseconds."""
    summary = json.loads((session / "complete.json").read_text())
    require(summary["video_success"] and not summary["dropped"], "Incomplete video or recording drops")
    codec = json.loads((session / "session.json").read_text()).get("codec", "h264")
    require(codec in ("h264", "mjpeg"), "Unsupported codec")
    jpeg = codec == "mjpeg"
    origin = summary["first_accepted_timestamp_us"]
    frames = {}
    maximum = Fraction(0)
    previous = 0
    for log in sorted(session.glob("*.frames.jsonl")):
        video = log.with_name(log.name.split(".")[0] + (".mov" if jpeg else ".ts"))
        probe = json.loads(subprocess.check_output([
            "ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
            "stream=codec_name,time_base:format_tags=artist:packet=pts", "-of", "json", str(video)
        ], timeout=180))
        stream = probe["streams"][0]
        require(stream["codec_name"] == codec, f"Unexpected codec in {video}")
        tick = Fraction(stream["time_base"]) * 1_000_000
        require(tick == (1 if jpeg else Fraction(100, 9)), f"Wrong clock in {video}")
        base = int(probe["format"]["tags"]["artist"]) if jpeg else origin
        with log.open() as records:
            for index, (line, packet) in enumerate(zip(records, probe["packets"], strict=True)):
                row = json.loads(line)
                time = row["timestamp_us"]
                require(time > previous and time == origin + row["pts_us"], f"Invalid capture time in {log}")
                require(row["capture_id"] not in frames, "Duplicate capture")
                if jpeg and index == 0:
                    require(base == time, f"Incorrect Artist in {video}")
                error = abs(base + packet["pts"] * tick - time)
                require(error <= tick / 2, f"Presentation time mismatch in {video} at frame {index}")
                maximum = max(maximum, error)
                frames[row["capture_id"]] = time
                previous = time
    require(len(frames) == summary["frames"] == summary["accepted"] > 0, "Missing frame records")
    return frames, float(maximum)


def check(session, events, bag):
    frames, error = captures(session)
    matched = set()
    observations = Counter()
    with events.open() as records:
        for line in records:
            event = json.loads(line)
            capture = event["capture_id"]
            stamp = event["frame_time_us"]
            if event["type"] == "采集" and capture in frames:
                require(frames[capture] == stamp, f"Diagnostic mismatch for capture {capture}")
                matched.add(capture)
            if event["type"] == "ObservationBbox" and stamp:
                require(frames.get(capture) == stamp, f"Observation mismatch for capture {capture}")
                observations[stamp * 1000] += 1
    require(len(matched) == len(frames) and observations, "Missing diagnostics or observations")

    boxes = Counter()
    imu = 0
    for database in bag.glob("*.db3"):
        db = sqlite3.connect(database.resolve().as_uri() + "?mode=ro", uri=True)
        try:
            rows = db.execute("SELECT type, timestamp, data FROM messages JOIN topics ON topic_id=topics.id "
                              "WHERE type IN ('vision_msgs/msg/Detection2D','sensor_msgs/msg/Imu')")
            for kind, timestamp, payload in rows:
                # Both ROS messages start with Header after the four-byte CDR serialization prefix.
                require(payload[:2] == b"\x00\x01", "Expected little-endian ROS 2 message")
                sec, ns = struct.unpack_from("<iI", payload, 4)
                require(timestamp == sec * 1_000_000_000 + ns, f"Bag timestamp mismatch for {kind}")
                if kind == "vision_msgs/msg/Detection2D":
                    boxes[timestamp] += 1
                else:
                    imu += 1
        finally:
            db.close()
    require(imu > 0 and not observations - boxes, "Missing IMU or frame-stamped detections")
    extra = list((boxes - observations).elements())
    require(len(extra) == 1 and extra[0] > max(observations), "Expected one final OFF control box")
    print(json.dumps(dict(frames=len(frames), max_error_us=error,
                          observations=sum(observations.values()), imu=imu)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("events", type=Path)
    parser.add_argument("bag", type=Path)
    args = parser.parse_args()
    check(args.session, args.events, args.bag)
