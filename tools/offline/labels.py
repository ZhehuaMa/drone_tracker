"""Validate optional single-target labels against the saved source-frame map."""
import json
import math
from pathlib import Path

from records import read_json, read_lines, sha256


def load_labels(run, settings):
    if settings.get("source_sha256") != run["run"]["video"]["sha256"]:
        raise ValueError("Analysis source_sha256 must match the saved source clip")
    target = settings.get("target_label")
    if not isinstance(target, str) or not target:
        raise ValueError("An explicit target_label is required with labels")
    path = Path(settings["labels"])
    try:
        content = read_json(path)
        rows = content["frames"] if isinstance(content, dict) else content
    except json.JSONDecodeError:
        rows = read_lines(path)
    if not isinstance(rows, list) or len(rows) != len(run["frames"]):
        raise ValueError("Labels require exactly one row per saved source frame")
    width, height = run["run"]["video"]["width"], run["run"]["video"]["height"]
    result = []
    for index, (row, frame) in enumerate(zip(rows, run["frames"])):
        if type(row.get("frame_index")) is not int or row["frame_index"] != index:
            raise ValueError("Duplicate, missing, or unordered label frame_index")
        time = row.get("timestamp_seconds")
        if type(time) not in (float, int) or not math.isfinite(time):
            raise ValueError("Finite label timestamp_seconds required")
        # Exported decimal timestamps can round; normalize once to the exact verified frame map.
        if abs(round(time * 1e9) - frame["relative_ns"]) > 500_000:
            raise ValueError(f"Label/source time mismatch at frame {index}")
        if row.get("width", width) != width or row.get("height", height) != height:
            raise ValueError("Label/source dimensions differ")
        entries = row.get("ground_truth")
        if not isinstance(entries, list) or len(entries) > 1:
            raise ValueError("ground_truth must explicitly contain zero or one target")
        box = None
        if entries:
            entry = entries[0]
            if entry.get("label") != target:
                raise ValueError("Conflicting label target identity")
            box = entry.get("bbox_xyxy_inclusive")
            if not isinstance(box, list) or len(box) != 4 or not all(type(value) in (float, int)
                    and math.isfinite(value) for value in box):
                raise ValueError("Invalid inclusive label box")
            left, top, right, bottom = box
            if not (0 <= left <= right < width and 0 <= top <= bottom < height):
                raise ValueError("Label box is outside source dimensions")
            box = [left, top, right + 1, bottom + 1]
        result.append(dict(frame_id=frame["frame_id"], frame_index=index, time_ns=frame["relative_ns"],
                           box=box, target=target, width=width, height=height, known_cut=bool(row.get("known_cut", False))))
    return result, {"sha256": sha256(path), "source_sha256": settings["source_sha256"], "target_label": target,
                    "timestamp_normalization": "saved source time; exported tolerance 0.5 ms"}
