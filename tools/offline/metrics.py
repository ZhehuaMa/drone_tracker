"""Version-one single-run operational metrics with explicit populations and clocks."""
from collections import Counter
import math
import statistics

from events import identity, standalone_observations


def descriptor(value, unit, count, window, complete=True, reason=None, **extra):
    available = complete and reason is None
    result = dict(metric_version=1, unit=unit, sample_count=count, window=window,
                  availability="available" if available else "unavailable",
                  reason=None if available else reason or "incomplete_evidence", value=value if available else None)
    if not available:
        result["observed_value"] = value
    result.update(extra)
    return result


def distribution(values, window, complete=True, samples=None):
    ordered = sorted(values)
    stats = None
    if ordered:
        stats = {"mean": statistics.fmean(ordered), "min": ordered[0], "max": ordered[-1]}
        stats.update({f"p{percent}": ordered[math.ceil(percent / 100 * len(ordered)) - 1]
                      for percent in (50, 95, 99)})
    return descriptor(stats, "ms", len(ordered), window, complete,
                      None if ordered else "no_event", percentile_policy="nearest_rank",
                      samples=samples or [])


def valid_box(row):
    box = row.get("observation")
    return (row.get("success") and row.get("valid") and isinstance(box, list) and len(box) == 4
            and all(type(value) in (float, int) and math.isfinite(value) for value in box)
            and box[2] > 0 and box[3] > 0)


def paired(events, start, end, field):
    starts = {identity(row, field): row for row in events if row["type"] == start}
    ends = {identity(row, field): row for row in events if row["type"] == end
            and not (end == "InitializeEnd" and (row["flags"] & 4096 or row["values"][0]))}
    return [(row, ends.get(key)) for key, row in starts.items()]


def compute(run, events, frames, integrity, settings):
    clock = run["run"]["clock"]
    m0, e0 = clock["monotonic_origin_ns"], clock["epoch_origin_ns"]
    duration = run["run"]["video"]["ending_ns"]
    windows = {"full": {"start_ns": 0, "end_ns": duration}, **settings.get("windows", {})}
    if windows["full"] != {"start_ns": 0, "end_ns": duration}:
        raise ValueError("The full window must retain the complete verified clip")
    complete = integrity["complete"]
    publications = sorted(run["publications"], key=lambda row: row["end_ns"])
    bbox_all = [row for row in publications if row["type"] == "vision_msgs/msg/Detection2D"
                and not row["control"] and row["success"]]
    round_ends = {(row["run_id"], row["round_id"]): row["mono_ns"]
                  for row in events if row["type"] == "RoundEnd"}
    initialized = {identity(row): row for row in events if row["type"] == "InitializeEnd"
                   and row["flags"] & 128 and not (row["flags"] & 4096 or row["values"][0])}
    result = {"schema_version": 1, "metric_version": 1, "complete": complete, "windows": {}}
    for name, selected in windows.items():
        if set(selected) != {"start_ns", "end_ns"}:
            raise ValueError(f"Window {name} needs start_ns and end_ns")
        lo, hi = selected["start_ns"], selected["end_ns"]
        if type(lo) is not int or type(hi) is not int or not 0 <= lo < hi <= duration:
            raise ValueError(f"Invalid window {name}")
        window = dict(selected, boundary="[start,end)", clock="relative_monotonic_ns")
        start, end = m0 + lo, m0 + hi
        inside = lambda time: start <= time < end
        metrics = {}
        def count(label, value, unit="count", sample_count=None, **extra):
            metrics[label] = descriptor(value, unit, value if sample_count is None and type(value) is int
                                        else sample_count or 0, window, complete, **extra)
        def durations(label, values, samples=None):
            metrics[label] = distribution(values, window, complete, samples)
        def ratio(label, numerator, denominator):
            metrics[label] = descriptor(numerator / denominator if denominator else None, "ratio", denominator,
                window, complete, None if denominator else "empty_denominator",
                numerator=numerator, denominator=denominator)
        pubs = [row for row in bbox_all if inside(row["end_ns"])]
        valid = sum(valid_box(row) for row in pubs)
        count("publication_count", len(pubs)); count("valid_publication_count", valid)
        count("invalid_publication_count", len(pubs) - valid)
        ratio("valid_publication_ratio", valid, len(pubs))
        times = [start] + [row["end_ns"] for row in pubs] + [end]
        count("max_no_publication_gap_ms", max(b - a for a, b in zip(times, times[1:])) / 1e6,
              "ms", len(pubs))
        first = bbox_all[0]["end_ns"] if bbox_all else end
        count("no_output_prefix_ms", max(0, min(first, end) - start) / 1e6, "ms", len(pubs),
              right_truncated=not bbox_all or first >= end)
        invalid_spans = []
        invalid_start = None
        for row in bbox_all:
            if not valid_box(row) and invalid_start is None:
                invalid_start = row["end_ns"]
            if valid_box(row) and invalid_start is not None:
                if max(invalid_start, start) < min(row["end_ns"], end):
                    invalid_spans.append((min(row["end_ns"], end) - max(invalid_start, start)) / 1e6)
                invalid_start = None
        if invalid_start is not None and invalid_start < end:
            invalid_spans.append((end - max(start, invalid_start)) / 1e6)
        count("max_invalid_span_ms", max(invalid_spans, default=0), "ms", len(invalid_spans))
        count("off_notification_count", sum(row["control"] and row["type"] == "vision_msgs/msg/Detection2D"
              and inside(row["end_ns"]) for row in publications))
        chosen = [row for row in events if inside(row["mono_ns"])]
        count("observation_suppressed_count", sum(row["type"] == "ObservationSuppressed" for row in chosen))
        count("failed_publication_attempt_count", sum(not row["success"] and inside(row["start_ns"])
              for row in publications))
        los = [row for row in publications if row["type"] == "geometry_msgs/msg/TwistStamped"
               and not row["control"] and row["success"] and inside(row["end_ns"])]
        count("los_publication_count", len(los))
        count("los_valid_count", sum(bool(row.get("valid")) and all(math.isfinite(v)
              for v in row.get("observation", [])) for row in los))
        observation_v2 = any(row.get("version", 1) >= 2 for row in events)
        if not los:
            standalone = standalone_observations(events)
            for label in ("los_publication_count", "los_valid_count"):
                metrics[label].update(
                    availability="not_applicable" if observation_v2 and standalone else "unavailable",
                    reason="standalone_protocol" if observation_v2 and standalone else "historical_field_absent",
                    value=None)
        for topic, rows in (("bbox", pubs), ("los", los)):
            source_age, supply_age, reference_age, evidence = [], [], [], []
            for row in rows:
                frame = frames.get(row["capture_id"])
                if frame is None:
                    continue
                source = (row["end_ns"] - (m0 + frame["relative_ns"])) / 1e6
                reference = (row["end_ns"] - (m0 + row["reference_ns"] - e0)) / 1e6
                source_age.append(source); reference_age.append(reference)
                supply = frame.get("supply")
                if supply is not None:
                    supply_age.append((row["end_ns"] - supply["attempt_ns"]) / 1e6)
                evidence.append(dict(attempt_id=row["attempt_id"], frame_id=row["capture_id"],
                                     source_ms=source, reference_ms=reference))
            for label, values in (("frame_age_at_publish_ms", source_age),
                                  ("input_supply_to_publish_ms", supply_age),
                                  ("prediction_lag_at_publish_ms", reference_age)):
                durations(topic + "_" + label, values, evidence)
                if topic == "bbox":
                    metrics[label] = metrics[topic + "_" + label]
        for label, begin_kind, end_kind, field in (("update", "UpdateStart", "UpdateEnd", "update_id"),
                ("detector", "DetectStart", "DetectEnd", "request_id"),
                ("initialization", "InitializeStart", "InitializeEnd", "update_id")):
            pairs = [(a, b) for a, b in paired(events, begin_kind, end_kind, field) if inside(a["mono_ns"])]
            count(label + "_count", len(pairs))
            durations(label + "_duration_ms", [(b["mono_ns"] - a["mono_ns"]) / 1e6 for a, b in pairs if b],
                      [dict(identity=identity(a, field), complete=b is not None,
                            finishes_after_window=bool(b and b["mono_ns"] >= end)) for a, b in pairs])
            if label == "initialization":
                count("initialization_success_count", sum(bool(b and b["flags"] & 128) for _, b in pairs))
                count("initialization_failure_count", sum(bool(b and not b["flags"] & 128) for _, b in pairs))
        updates = sum(row["type"] == "UpdateStart" for row in chosen)
        count("update_throughput_hz", updates / ((hi - lo) / 1e9), "Hz", updates)
        for label, kind, predicate in (
                ("request_accepted_count", "RequestDecision", lambda row: row["flags"] & 128),
                ("request_rejected_count", "RequestDecision", lambda row: not row["flags"] & 128),
                ("request_executed_count", "DetectStart", lambda row: True),
                ("request_completed_count", "DetectEnd", lambda row: True),
                ("result_read_count", "ResultRead", lambda row: True),
                ("result_overwritten_count", "ResultOverwrite", lambda row: True),
                ("request_cancelled_count", "RequestCancel", lambda row: True),
                ("request_superseded_count", "RequestCancel", lambda row: row["reason"] == "Superseded"),
                ("detector_inference_count", "DetectStage", lambda row: row["flags"] & 2048),
                ("detector_stage_count", "DetectStage", lambda row: True)):
            count(label, len({identity(row, "request_id") if "request" in label or "result" in label
                             else (row["producer_id"], row["producer_seq"])
                             for row in chosen if row["type"] == kind and predicate(row)}))
        rejects = Counter(row["reason"] for row in chosen if row["type"] == "RequestDecision" and not row["flags"] & 128)
        count("request_rejection_reasons", dict(sorted(rejects.items())))
        accepted = {identity(row, "request_id"): row for row in events
                    if row["type"] == "RequestDecision" and row["flags"] & 128}
        waits, ages = [], []
        for row in chosen:
            key = identity(row, "request_id")
            if row["type"] == "DetectStart" and key in accepted:
                waits.append((row["mono_ns"] - accepted[key]["mono_ns"]) / 1e6)
            if row["type"] == "ResultRead" and row["flags"] & 4:
                ages.append((row["mono_ns"] - (m0 + row["frame_time_us"] * 1000 - e0)) / 1e6)
        durations("request_queue_wait_ms", waits); durations("source_to_result_consumption_ms", ages)
        clear_reasons = {"NoTarget", "LowIou", "YoloJump", "NanoJump", "NoResultTimeout", "NanoUpdateFailed"}
        clears = [row for row in chosen if row["type"] == "Decision" and row["reason"] in clear_reasons and row["flags"] & 1024]
        count("clear_count", len(clears)); count("clear_count_by_reason", dict(sorted(Counter(row["reason"] for row in clears).items())))
        recovered, unrecovered = [], []
        recovery_samples = []
        for row in clears:
            round_end = round_ends.get((row["run_id"], row["round_id"]))
            next_valid = next((pub for pub in bbox_all if pub["round_id"] == row["round_id"]
                               and pub.get("run_id", row["run_id"]) == row["run_id"]
                               and pub["end_ns"] >= row["mono_ns"]
                               and (round_end is None or pub["end_ns"] <= round_end)
                               and valid_box(pub)), None)
            if next_valid:
                recovered.append((next_valid["end_ns"] - row["mono_ns"]) / 1e6)
                recovery_samples.append(dict(round_id=row["round_id"], clear_ns=row["mono_ns"],
                    publication_attempt_id=next_valid["attempt_id"], right_truncated=next_valid["end_ns"] >= end))
            else:
                observed_end = min(end, round_end) if round_end is not None else end
                unrecovered.append(dict(round_id=row["round_id"], clear_ns=row["mono_ns"],
                    end_ns=observed_end, round_end_ns=round_end,
                    ending="round_end" if round_end is not None and round_end <= end else "window_end",
                    right_truncated=round_end is None or end < round_end,
                    wait_lower_bound_ms=max(0, observed_end - row["mono_ns"]) / 1e6))
        durations("recovery_latency_ms", recovered, recovery_samples)
        metrics["recovery_latency_ms"]["unrecovered"] = unrecovered
        count("recovered_count", len(recovered)); count("unrecovered_count", len(unrecovered))
        # The raw phase duration is InitializeEnd→CatchupEnd; CatchupEnd.duration_ns is not populated.
        catchups = [(initialized[identity(row)], row) for row in events if row["type"] == "CatchupEnd"
                    and row["counts"][0] > 0 and identity(row) in initialized
                    and inside(initialized[identity(row)]["mono_ns"])]
        summaries = [finish for _, finish in catchups]
        steps = [row for row in events if row["type"] == "CatchupStep"
                 and inside(row["mono_ns"] - row["duration_ns"])]
        count("catchup_attempt_count", len(summaries))
        count("catchup_success_count", sum(bool(row["flags"] & 128) for row in summaries))
        count("catchup_failure_count", sum(not row["flags"] & 128 for row in summaries))
        for label, index in (("catchup_step_count", 0), ("catchup_step_success_count", 1), ("catchup_step_failure_count", 2)):
            count(label, sum(row["counts"][index] for row in summaries))
        durations("catchup_duration_ms", [(finish["mono_ns"] - begin["mono_ns"]) / 1e6
                                         for begin, finish in catchups],
            [dict(identity=identity(begin), start_ns=begin["mono_ns"], end_ns=finish["mono_ns"],
                  finishes_after_window=finish["mono_ns"] >= end) for begin, finish in catchups])
        durations("catchup_step_duration_ms", [row["duration_ns"] / 1e6 for row in steps],
            [dict(identity=identity(row), capture_id=row.get("capture_id"),
                  start_ns=row["mono_ns"] - row["duration_ns"], end_ns=row["mono_ns"],
                  finishes_after_window=row["mono_ns"] >= end) for row in steps])
        recovery_updates = {identity(row) for row in events if row["type"] == "InitializeStart"}
        durations("recovery_update_duration_ms", [(b["mono_ns"] - a["mono_ns"]) / 1e6
            for a, b in paired(events, "UpdateStart", "UpdateEnd", "update_id")
            if b and inside(a["mono_ns"]) and identity(a) in recovery_updates])
        selected_frames = [row for row in frames.values() if lo <= row["relative_ns"] < hi]
        counts = Counter(row["disposition"] for row in selected_frames)
        count("planned_frame_count", len(selected_frames))
        count("frame_dispositions", dict(sorted(counts.items())))
        count("supplied_frame_count", sum("supply" in row for row in selected_frames))
        count("enqueued_frame_count", sum(row.get("supply", {}).get("enqueued", False) for row in selected_frames))
        durations("supply_lateness_ms", [row["supply"]["lateness_ns"] / 1e6 for row in selected_frames if "supply" in row])
        preparation = run["preparation"]
        count("preparation_duration_ms", (preparation["end_ns"] - preparation["begin_ns"]) / 1e6, "ms", 1)
        for key in ("cached_frames", "cached_bytes", "resident_bytes", "peak_resident_bytes", "available_memory_before_bytes"):
            count(key, preparation[key], "bytes" if "bytes" in key else "count", 1)
        result["windows"][name] = metrics
    return result
