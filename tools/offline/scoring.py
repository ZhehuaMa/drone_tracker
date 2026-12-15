"""Capture-frame and predicted-observation populations remain separate."""
from collections import Counter, defaultdict
import math

from interpolation import interpolate
from metrics import descriptor, distribution, valid_box


def edges(observation):
    x, y, width, height = observation
    return [x - width / 2, y - height / 2, x + width / 2, y + height / 2]


def geometry(output, label):
    overlap = max(0, min(output[2], label[2]) - max(output[0], label[0])) * max(
        0, min(output[3], label[3]) - max(output[1], label[1]))
    area = lambda box: max(0, box[2] - box[0]) * max(0, box[3] - box[1])
    union = area(output) + area(label) - overlap
    center_error = math.hypot((output[0] + output[2] - label[0] - label[2]) / 2,
                              (output[1] + output[3] - label[1] - label[3]) / 2)
    return overlap / union if union else 0, center_error


def visible_segments(rows, ending_ns):
    """Build full source-time intervals before selecting an analysis window."""
    segments, segment, seen_rounds = [], [], set()
    for row in rows:
        if segment and (not row["visible"] or row["round_id"] != segment[0]["round_id"]):
            round_id = segment[0]["round_id"]
            segments.append(dict(rows=segment, end_ns=row["time_ns"], round_id=round_id,
                kind="reacquisition" if round_id in seen_rounds else "acquisition",
                ending="absence" if row["round_id"] == round_id else "round_boundary"))
            seen_rounds.add(round_id)
            segment = []
        if row["round_id"] and row["visible"]:
            segment.append(row)
    if segment:
        round_id = segment[0]["round_id"]
        segments.append(dict(rows=segment, end_ns=ending_ns, round_id=round_id,
            kind="reacquisition" if round_id in seen_rounds else "acquisition", ending="clip_end"))
    return segments


def interval_scores(segments, lo, hi, cutoff):
    acquisitions, misses = [], []
    for segment in segments:
        rows = segment["rows"]
        onset, finish = rows[0]["time_ns"], segment["end_ns"]
        left, right = max(onset, lo), min(finish, hi)
        if left >= right:
            continue
        is_hit = lambda row: row["iou"] is not None and row["iou"] >= cutoff
        first_hit = next((row["time_ns"] for row in rows if is_hit(row)), None)
        if first_hit is None or first_hit >= left:
            observed_hit = first_hit if first_hit is not None and first_hit < right else None
            acquisitions.append(dict(round_id=segment["round_id"], kind=segment["kind"],
                onset_ns=onset, start_ns=left, end_ns=right, ending=segment["ending"],
                hit_ns=observed_hit, duration_ms=(observed_hit - onset) / 1e6 if observed_hit is not None else None,
                observed_lower_bound_ms=((observed_hit if observed_hit is not None else right) - left) / 1e6,
                left_truncated=left > onset, right_truncated=right < finish or segment["ending"] == "clip_end"))
        miss_start = None
        for index, row in enumerate(rows):
            if not is_hit(row) and miss_start is None:
                miss_start = row["time_ns"]
            if miss_start is not None and (is_hit(row) or index == len(rows) - 1):
                miss_end = row["time_ns"] if is_hit(row) else finish
                clipped_left, clipped_right = max(miss_start, lo), min(miss_end, hi)
                if clipped_left < clipped_right:
                    misses.append(dict(round_id=segment["round_id"], start_ns=clipped_left,
                        end_ns=clipped_right, duration_ms=(clipped_right - clipped_left) / 1e6,
                        left_truncated=clipped_left > miss_start,
                        right_truncated=clipped_right < miss_end or (miss_end == finish
                            and segment["ending"] == "clip_end"), ending=segment["ending"]))
                miss_start = None
    return acquisitions, misses


def score(run, frames, labels, integrity, windows):
    clock = run["run"]["clock"]
    epoch = clock["epoch_origin_ns"]
    attempts = [row for row in run["publications"] if row["type"] == "vision_msgs/msg/Detection2D"
                and not row["control"]]
    publications = [row for row in attempts if row["success"]]
    by_frame = defaultdict(list)
    for row in attempts:
        by_frame[row["capture_id"]].append(row)
    frame_rows, observation_rows = [], []
    for label in labels:
        frame = frames[label["frame_id"]]
        row = dict(frame_id=frame["frame_id"], frame_index=label["frame_index"], time_ns=label["time_ns"],
                   round_id=frame.get("round_id", 0), visible=label["box"] is not None,
                   disposition=frame["disposition"], status="inactive", valid=False, iou=None, center_error_px=None)
        if row["round_id"]:
            outputs = by_frame.get(frame["frame_id"], [])
            capture = [output for output in outputs
                       if output["reference_ns"] == frame["rebased_ns"] // 1000 * 1000]
            if len(capture) > 1:
                row["status"] = "ambiguous_capture_evidence"
            elif capture:
                output = capture[0]
                row.update(attempt_id=output["attempt_id"], valid=bool(valid_box(output)),
                           status="publication_failed" if not output["success"] else
                           "valid_output" if valid_box(output) else "invalid_output")
                if row["valid"] and label["box"] is not None:
                    row["iou"], row["center_error_px"] = geometry(edges(output["observation"]), label["box"])
                    row["placement_iou_50"] = row["iou"] >= 0.50
                    row["placement_iou_75"] = row["iou"] >= 0.75
                    if not row["placement_iou_50"]:
                        row["status"] = "misplaced_output"
                elif row["valid"]:
                    row["status"] = "false_track"
            elif outputs:
                row["status"] = "capture_time_unavailable"
            else:
                suppressed = [item for item in frame.get("suppressed_observations", [])
                              if item["round_id"] == row["round_id"]]
                skipped = [item for item in frame.get("skipped_publications", [])
                           if item["round_id"] == row["round_id"]]
                if suppressed:
                    row.update(status="suppressed_publication", suppression=suppressed)
                elif skipped:
                    row.update(status="selected_not_consumed", publication_skip=skipped)
                elif frame["disposition"] in ("consumer_skipped", "queue_rejected", "termination_residual",
                                               "round_stop_residual", "unsupplied"):
                    row["status"] = frame["disposition"]
                else:
                    row["status"] = "missing_evidence"
        frame_rows.append(row)
    for output in publications:
        frame = frames.get(output["capture_id"])
        if frame is None or output["reference_ns"] == frame["rebased_ns"] // 1000 * 1000:
            continue
        reference = output["reference_ns"] - epoch
        support = interpolate(labels, reference)
        row = dict(support, attempt_id=output["attempt_id"], observation_id=output["observation_id"],
                   frame_id=output["capture_id"], round_id=output["round_id"], valid=bool(valid_box(output)),
                   iou=None, center_error_px=None)
        if support["box"] is not None and row["valid"]:
            row["iou"], row["center_error_px"] = geometry(edges(output["observation"]), support["box"])
        observation_rows.append(row)
    segments = visible_segments(frame_rows, run["run"]["video"]["ending_ns"])
    result = {"schema_version": 1, "interpolation_policy_version": 1, "windows": {}}
    for name, selected in windows.items():
        lo, hi = selected["start_ns"], selected["end_ns"]
        window = dict(selected, boundary="[start,end)", clock="source_relative_ns")
        active = [row for row in frame_rows if row["round_id"] and lo <= row["time_ns"] < hi]
        visible = [row for row in active if row["visible"]]
        absent = [row for row in active if not row["visible"]]
        valid = [row for row in visible if row["valid"]]
        capture_complete = integrity["complete"] and not any(row["status"] in (
            "capture_time_unavailable", "missing_evidence", "ambiguous_capture_evidence") for row in active)
        metrics = {}
        def ratio(label, numerator, denominator, population):
            metrics[label] = descriptor(numerator / denominator if denominator else None, "ratio", denominator,
                window, capture_complete, None if denominator else "empty_denominator",
                numerator=numerator, denominator=denominator, population=population)
        metrics["visible_frame_count"] = descriptor(len(visible), "count", len(visible), window, integrity["complete"])
        metrics["absent_frame_count"] = descriptor(len(absent), "count", len(absent), window, integrity["complete"])
        ratio("visible_box_coverage", len(valid), len(visible), "all active visible source frames")
        ratio("false_track_rate", sum(row["valid"] for row in absent), len(absent), "all active absent source frames")
        for cutoff in (0.50, 0.75):
            suffix = str(round(cutoff * 100))
            hits = sum(row["iou"] is not None and row["iou"] >= cutoff for row in visible)
            ratio("visible_frame_success_iou_" + suffix, hits, len(visible), "all active visible source frames")
            ratio("box_placement_success_iou_" + suffix, hits, len(valid), "valid boxes on visible source frames")
            acquisitions, miss_intervals = interval_scores(segments, lo, hi, cutoff)
            metrics["acquisition_intervals_iou_" + suffix] = descriptor(acquisitions, "interval", len(acquisitions),
                window, capture_complete)
            metrics["longest_visible_miss_ms_iou_" + suffix] = descriptor(
                max((item["duration_ms"] for item in miss_intervals), default=0), "ms",
                len(miss_intervals), window, capture_complete, None if visible else "no_visible_frames",
                intervals=miss_intervals)
        errors = [row["center_error_px"] for row in valid if row["center_error_px"] is not None]
        metrics["center_error_px"] = distribution(errors, window, capture_complete)
        metrics["center_error_px"]["unit"] = "pixels"
        predictions = [row for row in observation_rows if lo <= row["reference_ns"] < hi]
        support = Counter(row["classification"] for row in predictions)
        scorable = [row for row in predictions if row["classification"] != "unscorable"]
        present = [row for row in scorable if row["box"] is not None]
        valid_present = [row for row in present if row["valid"]]
        absent_predictions = [row for row in scorable if row["box"] is None]
        predicted = dict(total_observation_count=len(predictions), scorable_count=len(scorable),
                         unresolved_count=len(predictions) - len(scorable), classifications=dict(sorted(support.items())),
                         unresolved_reasons=dict(sorted(Counter(row["reason"] for row in predictions if row["reason"]).items())))
        for cutoff in (0.50, 0.75):
            hits = sum(row["iou"] is not None and row["iou"] >= cutoff for row in present)
            predicted["visible_observation_success_iou_" + str(round(cutoff * 100))] = descriptor(
                hits / len(present) if present else None, "ratio", len(present), window, integrity["complete"],
                None if present else "empty_denominator", numerator=hits, denominator=len(present),
                population="scorable visible predicted observations")
            predicted["box_placement_success_iou_" + str(round(cutoff * 100))] = descriptor(
                hits / len(valid_present) if valid_present else None, "ratio", len(valid_present), window,
                integrity["complete"], None if valid_present else "empty_denominator", numerator=hits,
                denominator=len(valid_present), population="valid predicted boxes on scorable visible references")
        predicted["false_track_rate"] = descriptor(sum(row["valid"] for row in absent_predictions) / len(absent_predictions)
            if absent_predictions else None, "ratio", len(absent_predictions), window, integrity["complete"],
            None if absent_predictions else "empty_denominator", numerator=sum(row["valid"] for row in absent_predictions),
            denominator=len(absent_predictions), population="scorable absent predicted observations")
        predicted["center_error_px"] = distribution(
            [row["center_error_px"] for row in valid_present if row["center_error_px"] is not None],
            window, integrity["complete"])
        predicted["center_error_px"].update(unit="pixels",
            population="valid predicted boxes on scorable visible references")
        result["windows"][name] = dict(capture_time=metrics, predicted_observations=predicted)
    return result, frame_rows, observation_rows
