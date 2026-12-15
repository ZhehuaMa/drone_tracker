#!/usr/bin/env python3
"""Evaluate one saved Offline run without model execution or ROS imports."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

from integrity import validate
from labels import load_labels
from metrics import compute
from records import analysis_settings, read_run, sha256
from report import write_report
from scoring import score


def evaluate(directory, output, settings=None):
    root = Path(directory).resolve(strict=True)
    destination = Path(output).resolve()
    if destination.exists() or destination.is_relative_to(root) or root.is_relative_to(destination):
        raise ValueError("Evaluation needs a new destination outside the immutable run")
    settings = settings or {}
    run = read_run(root)
    integrity, events, frames = validate(run)
    metrics = {"schema_version": 1}
    if run["run"].get("clock") and run["preparation"].get("complete"):
        metrics["operational"] = compute(run, events, frames, integrity, settings)
    else:
        metrics["operational"] = dict(schema_version=1, complete=False, windows={},
                                      availability="unavailable", reason="playback_not_released")
    frame_rows = [dict(frame_id=row["frame_id"], relative_ns=row["relative_ns"],
                       disposition=row["disposition"], round_id=row.get("round_id", 0))
                  for row in frames.values()]
    observation_rows, label_identity = [], None
    if "labels" in settings and frames and run["run"].get("clock"):
        labels, label_identity = load_labels(run, settings)
        windows = {name: values["publication_count"]["window"] for name, values
                   in metrics["operational"]["windows"].items()}
        windows = {name: {"start_ns": value["start_ns"], "end_ns": value["end_ns"]} for name, value in windows.items()}
        metrics["accuracy"], frame_rows, observation_rows = score(run, frames, labels, integrity, windows)
    sources = {path.name: sha256(path) for path in sorted(Path(__file__).parent.glob("*.py"))}
    identity = dict(schema_version=1, evaluator_version=1, interpolation_policy_version=1,
                    execution_completion_sha256=sha256(root / "completion.json") if (root / "completion.json").exists() else None,
                    execution_program_sha256=run["run"]["program_sha256"], evaluator_sources=sources,
                    settings={key: value for key, value in settings.items() if key != "labels"}, labels=label_identity)
    canonical = json.dumps(identity, sort_keys=True, separators=(",", ":")).encode()
    identity["analysis_sha256"] = hashlib.sha256(canonical).hexdigest()
    destination.mkdir(parents=True, exist_ok=False)
    write_report(destination, identity, integrity, metrics, frame_rows, observation_rows)
    return 0 if integrity["complete"] else 1


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_directory")
    parser.add_argument("--output", required=True)
    parser.add_argument("--analysis")
    args = parser.parse_args(argv)
    try:
        return evaluate(args.run_directory, args.output, analysis_settings(args.analysis))
    except (ValueError, OSError, KeyError, TypeError) as error:
        print(f"Offline evaluation: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
