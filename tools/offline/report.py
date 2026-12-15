"""Deterministic English and machine-readable reports for one immutable execution."""
import csv
import json
from pathlib import Path


def write_json(path, value):
    Path(path).write_text(json.dumps(value, sort_keys=True, indent=2, allow_nan=False) + "\n")


def write_csv(path, rows):
    fields = sorted({key for row in rows for key in row})
    with Path(path).open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields or ["no_rows"])
        writer.writeheader()
        for row in rows:
            writer.writerow({key: json.dumps(value, sort_keys=True) if isinstance(value, (dict, list)) else value
                             for key, value in row.items()})


def write_report(output, analysis, integrity, metrics, frame_rows, observation_rows):
    output = Path(output)
    write_json(output / "analysis.json", analysis)
    write_json(output / "integrity.json", integrity)
    write_json(output / "metrics.json", metrics)
    write_csv(output / "frames.csv", frame_rows)
    write_csv(output / "observations.csv", observation_rows)
    lines = ["# Offline execution evaluation", "", "This report describes one saved execution.", "",
             f"Evidence completeness: {'complete' if integrity['complete'] else 'incomplete'}.", "",
             "Publication latency ends when the actual ROS publication call completes successfully. "
             "It does not measure subscriber receipt or disk-write completion.", ""]
    if integrity["issues"]:
        lines += ["## Evidence issues", ""] + ["- " + issue for issue in integrity["issues"]] + [""]
    for name, values in metrics.get("operational", {}).get("windows", {}).items():
        lines += [f"## Operational window: {name}", "", "| Metric | Value | Unit | Samples | Availability |",
                  "|---|---:|---|---:|---|"]
        for key, value in values.items():
            summary = value["value"]
            if isinstance(summary, dict) and "mean" in summary:
                summary = "mean={:.6g}, p95={:.6g}, p99={:.6g}".format(summary["mean"], summary["p95"], summary["p99"])
            elif isinstance(summary, (dict, list)):
                summary = json.dumps(summary, sort_keys=True)
            lines.append(f"| {key} | {summary} | {value['unit']} | {value['sample_count']} | "
                         f"{value['availability']}{': ' + value['reason'] if value['reason'] else ''} |")
        lines.append("")
    for name, scores in metrics.get("accuracy", {}).get("windows", {}).items():
        lines += [f"## Accuracy window: {name}", "", "Capture-time ratios retain all active visible source frames, "
                  "including known skipped frames. Predicted-observation ratios use their separate scorable populations.", ""]
        for key in ("visible_box_coverage", "visible_frame_success_iou_50", "visible_frame_success_iou_75",
                    "box_placement_success_iou_50", "box_placement_success_iou_75", "false_track_rate"):
            value = scores["capture_time"][key]
            lines.append(f"- {key}: {value['value']} ({value['numerator']}/{value['denominator']}); "
                         f"{value['availability']}.")
        predicted = scores["predicted_observations"]
        lines += ["", f"Predictions: {predicted['total_observation_count']} total, {predicted['scorable_count']} scorable, "
                  f"{predicted['unresolved_count']} unresolved. Interpolation policy: 1.", ""]
        error = predicted["center_error_px"]
        lines += [f"Predicted center error: {json.dumps(error['value'], sort_keys=True)} pixels; "
                  f"{error['sample_count']} samples; {error['availability']}"
                  f"{': ' + error['reason'] if error['reason'] else ''}. "
                  f"Population: {error['population']}.", ""]
    if "accuracy" not in metrics:
        lines += ["Ground-truth accuracy is unavailable because no verified labels were supplied.", ""]
    (output / "report.md").write_text("\n".join(lines))
