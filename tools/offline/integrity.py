"""Independently validate raw diagnostics, closed output bags, and immutable file inventory."""
from collections import Counter, defaultdict
from contextlib import closing
import hashlib
from pathlib import Path
import sqlite3
import struct
import zlib

from events import EVENT, decode_event, identity, reconcile, standalone_observations
from records import sha256

HEADER = struct.Struct("<IHHIII")


def scan_diagnostics(path):
    events, errors, commits = [], [], []
    complete, end_boundary, offset = False, 0, 0
    with path.open("rb") as stream:
        while raw := stream.read(HEADER.size):
            if len(raw) != HEADER.size:
                errors.append(f"{path.name}: partial diagnostic header")
                break
            magic, version, kind, length, crc, endian = HEADER.unpack(raw)
            if magic != 0x44544731 or version != 2 or endian != 0x01020304 or length > 1048576:
                errors.append(f"{path.name}: unsupported diagnostic header")
                break
            data = stream.read(length)
            zero = HEADER.pack(magic, version, kind, length, 0, endian)
            if len(data) != length or zlib.crc32(data) ^ zlib.crc32(zero) != crc:
                errors.append(f"{path.name}: diagnostic CRC or partial payload")
                break
            if kind == 1 and length and length % EVENT.size == 0:
                try:
                    events.extend(decode_event(data[i:i + EVENT.size]) for i in range(0, length, EVENT.size))
                except ValueError as error:
                    errors.append(str(error))
                    break
            elif kind == 2 and length == 96:
                commit = struct.unpack("<12Q", data)
                if commit[0] != offset or any(commit[7:]):
                    errors.append(f"{path.name}: invalid commit offset or committed event loss")
                commits.append(commit)
            elif kind == 3 and length == 4:
                complete = struct.unpack("<I", data)[0] == 1
                end_boundary = offset + HEADER.size + length
            else:
                errors.append(f"{path.name}: invalid diagnostic record")
                break
            offset += HEADER.size + length
    if not complete or not commits or commits[-1][0] < end_boundary:
        errors.append(f"{path.name}: synchronized normal diagnostic end missing")
    return events, errors


def pair_issues(events, start, end, field):
    counts = defaultdict(lambda: [0, 0])
    for row in events:
        if row["type"] not in (start, end):
            continue
        if end == "InitializeEnd" and row["type"] == end and (row["flags"] & 4096 or row["values"][0]):
            continue
        key = (row["run_id"],) if start == "RunStart" else identity(row, field)
        counts[key][row["type"] == end] += 1
    return [f"Unpaired {start}/{end}: {key}: {count}" for key, count in counts.items() if count != [1, 1]]


def publication_issues(publications, events, frames):
    """Reconcile source capture with the independently saved diagnostic call outcomes."""
    standalone = standalone_observations(events)
    evidence = defaultdict(list)
    kinds = {"vision_msgs/msg/Detection2D": "Bbox", "geometry_msgs/msg/TwistStamped": "Los"}
    for event in events:
        if event["type"] in ("ObservationBbox", "ObservationLos", "PublishStart", "PublishEnd",
                              "LosPublishStart", "LosPublishEnd", "ControlBboxStart", "ControlBboxEnd",
                              "ControlLosStart", "ControlLosEnd"):
            key = (event["run_id"], event["round_id"], event["values"][0], event["type"])
            evidence[key].append(event)
    errors, captured = [], Counter()
    for publication in publications:
        kind = kinds.get(publication["type"])
        if kind is None:
            continue
        key = (publication["run_id"], publication["round_id"], publication["observation_id"])
        captured[key + ("Observation" + kind,)] += 1
        prefix = "Control" + kind if publication["control"] else "Publish" if kind == "Bbox" else "LosPublish"
        rows = [evidence[key + (name,)] for name in ("Observation" + kind, prefix + "Start", prefix + "End")]
        if any(len(group) != 1 for group in rows):
            errors.append(f"Publication diagnostic linkage is not one-to-one: {publication['attempt_id']}")
            continue
        observation, start, end = (group[0] for group in rows)
        fields = ("run_id", "round_id", "capture_id", "update_id", "request_id", "frame_time_us")
        if any(publication.get(field) != event[field] for event in (observation, start, end) for field in fields):
            errors.append(f"Publication source/update/request identity mismatch: {publication['attempt_id']}")
        if (publication.get("success") is not bool(end["flags"] & 128)
                or publication.get("valid") is not bool(observation["flags"] & 16)
                or publication["end_ns"] - publication["start_ns"] != end["duration_ns"]
                or not start["mono_ns"] <= publication["start_ns"] <= publication["end_ns"] <= end["mono_ns"]):
            errors.append(f"Publication call outcome or timing contradicts diagnostics: {publication['attempt_id']}")
        if not publication["control"]:
            if standalone and any(not event["flags"] & 4 or event["counts"][0] != 0
                                  or event["frame_time_us"] * 1000 != event["values"][1]
                                  for event in (observation, start, end)):
                errors.append(f"Standalone observation differs from capture time: {publication['attempt_id']}")
            frame = frames.get(publication["capture_id"])
            if (frame is None or frame["disposition"] != "selected"
                    or frame["round_id"] != publication["round_id"]
                    or frame["rebased_ns"] // 1000 != publication["frame_time_us"]):
                errors.append(f"Publication does not identify its selected source frame: {publication['attempt_id']}")
    for key in evidence:
        if key[-1] in ("ObservationBbox", "ObservationLos") and captured[key] != 1:
            errors.append(f"Raw observation has no unique captured attempt: {key}")
    return errors


def frame_supply_issues(run, frames, events):
    """A complete source inventory needs exactly one recorded timed attempt per frame."""
    errors, supplied, selected = [], Counter(), Counter()
    origin = run["run"].get("clock", {}).get("monotonic_origin_ns")
    for row in run["replay"]:
        if row.get("kind") != "frame":
            continue
        supplied[row["frame_id"]] += 1
        frame = frames.get(row["frame_id"])
        if (frame is None or origin is None or row.get("planned_ns") != origin + frame["relative_ns"]
                or row.get("completion_ns", -1) < row.get("attempt_ns", 0)
                or row.get("lateness_ns") != row.get("attempt_ns", 0) - row.get("planned_ns", 0)):
            errors.append(f"Invalid frame supply clock/identity: {row['frame_id']}")
        elif bool(row.get("enqueued")) != (frame["disposition"] not in ("inactive", "queue_rejected")):
            errors.append(f"Frame admission contradicts terminal disposition: {row['frame_id']}")
    if set(supplied) != set(frames) or any(count != 1 for count in supplied.values()):
        errors.append("Frame timed-supply conservation failed")
    for row in events:
        if row["type"] not in ("FrameSelect", "FrameSkip"):
            continue
        selected[row["capture_id"]] += 1
        if row["capture_id"] not in frames:
            errors.append("Diagnostic selection references an unknown source frame")
    if any(count != 1 for count in selected.values()):
        errors.append("Source frame has duplicate selection/skip evidence")
    return errors


def catchup_issues(events):
    """Catch-up follows one successful initialization and conserves actual step outcomes."""
    initializations, summaries, steps = defaultdict(list), defaultdict(list), defaultdict(list)
    for row in events:
        key = identity(row)
        if (row["type"] == "InitializeEnd" and row["flags"] & 128
                and not (row["flags"] & 4096 or row["values"][0])):
            initializations[key].append(row)
        elif row["type"] == "CatchupEnd":
            summaries[key].append(row)
        elif row["type"] == "CatchupStep":
            steps[key].append(row)
    errors = []
    for key in initializations.keys() | summaries.keys() | steps.keys():
        if len(initializations[key]) != 1 or len(summaries[key]) != 1:
            errors.append(f"Unpaired initialization/catch-up: {key}")
            continue
        begin, finish = initializations[key][0], summaries[key][0]
        successes = sum(bool(row["flags"] & 128) for row in steps[key])
        if finish["counts"][:3] != [len(steps[key]), successes, len(steps[key]) - successes]:
            errors.append(f"Catch-up step conservation failed: {key}")
        if (finish["mono_ns"] < begin["mono_ns"] or any(
                row["mono_ns"] - row["duration_ns"] < begin["mono_ns"]
                or row["mono_ns"] > finish["mono_ns"] for row in steps[key])):
            errors.append(f"Catch-up timing contradicts initialization/summary: {key}")
    return errors


def validate(run):
    root, errors = run["root"], list(run.get("record_issues", []))
    completion = run["completion"]
    if not completion.get("complete") or completion.get("exit_code") != 0:
        errors.append("Execution is incomplete: " + completion.get("reason", "unknown"))
    hashes = completion.get("file_sha256", {})
    actual_files = {str(path.relative_to(root)) for path in root.rglob("*")
                    if path.is_file() and path.name != "completion.json"}
    if actual_files != set(hashes):
        errors.append("Saved file inventory differs from closed completion inventory")
    for name, expected in hashes.items():
        path = root / name
        if not path.resolve().is_relative_to(root) or path.is_symlink() or not path.is_file():
            errors.append(f"Invalid evidence path: {name}")
        elif sha256(path) != expected:
            errors.append(f"Changed evidence file: {name}")
    events = []
    diagnostic_files = sorted((root / "diagnostics").rglob("*.dtd"))
    if not diagnostic_files:
        errors.append("Current-run raw diagnostics missing")
    for path in diagnostic_files:
        rows, issues = scan_diagnostics(path)
        events.extend(rows)
        errors.extend(issues)
    events.sort(key=lambda row: (row["mono_ns"], row["producer_id"], row["producer_seq"]))
    if sum(row["type"] == "RunStart" for row in events) != 1 or sum(row["type"] == "RunEnd" for row in events) != 1:
        errors.append("Exactly one current diagnostic run lifecycle is required")
    sequences = defaultdict(list)
    for row in events:
        if row["run_id"] != run["run"].get("diagnostic_run_id"):
            errors.append("Diagnostic run identity mismatch")
        if row["producer_seq"]:
            sequences[row["producer_id"]].append(row["producer_seq"])
        if row["type"] in ("Gap", "AbnormalEnd"):
            errors.append("Diagnostic loss or abnormal end")
    for producer, sequence in sequences.items():
        if sorted(sequence) != list(range(1, max(sequence) + 1)):
            errors.append(f"Diagnostic sequence gap/duplicate for producer {producer}")
    for start, end, field in (("RunStart", "RunEnd", "run_id"), ("RoundStart", "RoundEnd", "round_id"),
                              ("UpdateStart", "UpdateEnd", "update_id"), ("DetectStart", "DetectEnd", "request_id"),
                              ("InitializeStart", "InitializeEnd", "update_id")):
        errors.extend(pair_issues(events, start, end, field))
    errors.extend(catchup_issues(events))
    accepted = {identity(row, "request_id") for row in events
                if row["type"] == "RequestDecision" and row["flags"] & 128}
    terminal = {identity(row, "request_id") for row in events if row["type"] in ("DetectEnd", "RequestCancel")}
    for key in sorted(accepted - terminal):
        errors.append(f"Accepted request has no terminal outcome: {key}")
    observations = defaultdict(Counter)
    legacy_pair = not standalone_observations(events)
    for row in events:
        if row["type"] in ("ObservationBbox", "ObservationLos", "PublishStart", "PublishEnd", "LosPublishStart",
                            "LosPublishEnd", "ControlBboxStart", "ControlBboxEnd", "ControlLosStart", "ControlLosEnd"):
            observations[(row["run_id"], row["round_id"], row["values"][0])][row["type"]] += 1
    for key, counts in observations.items():
        control = any(name.startswith("Control") for name in counts)
        required = ({"ObservationBbox", "ObservationLos"} if legacy_pair else {"ObservationBbox"}) | (
            set("ControlBboxStart ControlBboxEnd ControlLosStart ControlLosEnd".split())
            if control and legacy_pair else set("ControlBboxStart ControlBboxEnd".split())
            if control else set("PublishStart PublishEnd LosPublishStart LosPublishEnd".split())
            if legacy_pair else set("PublishStart PublishEnd".split()))
        if set(counts) != required or any(count != 1 for count in counts.values()):
            errors.append(f"Incomplete observation evidence: {key}")
    frame_ids = [row["frame_id"] for row in run["frames"]]
    if frame_ids != list(range(1, run["run"].get("video", {}).get("frame_count", 0) + 1)):
        errors.append("Source frame identity inventory is incomplete or duplicated")
    if sorted(row["frame_id"] for row in run["dispositions"]) != frame_ids:
        errors.append("Source disposition conservation failed")
    clock = run["run"].get("clock", {})
    previous = None
    for frame in run["frames"]:
        relative = frame["relative_ns"]
        if (type(relative) is not int or relative < 0 or (previous is not None and relative <= previous)
                or frame.get("rebased_ns") != clock.get("epoch_origin_ns", 0) + relative):
            errors.append("Frame time identity or saved clock mapping is invalid")
        previous = relative
    attempts = [row["attempt_id"] for row in run["publications"]]
    if attempts != list(range(1, len(attempts) + 1)):
        errors.append("Duplicate or missing publication attempt identity")
    bags, bag_counts = [], Counter()
    if not (root / "outputs" / "metadata.yaml").is_file():
        errors.append("Closed output bag metadata missing")
    for path in sorted((root / "outputs").glob("*.db3")):
        with closing(sqlite3.connect(path.as_uri() + "?mode=ro&immutable=1", uri=True)) as database:
            rows = database.execute("SELECT topics.name, topics.type, messages.data FROM messages "
                                    "JOIN topics ON topics.id=messages.topic_id ORDER BY messages.id").fetchall()
            bags.extend(rows)
            bag_counts.update(row[0] for row in rows)
    for publication in run["publications"]:
        if publication.get("end_ns", 0) < publication.get("start_ns", 0):
            errors.append("Publication completion precedes its call start")
        if publication["type"] in ("vision_msgs/msg/Detection2D", "geometry_msgs/msg/TwistStamped"):
            kind = "ObservationBbox" if publication["type"] == "vision_msgs/msg/Detection2D" else "ObservationLos"
            payload = [row for row in events if row["type"] == kind
                       and row["run_id"] == publication.get("run_id")
                       and row["round_id"] == publication.get("round_id")
                       and row["values"][0] == publication.get("observation_id")]
            if (len(payload) != 1 or payload[0]["values"][1] != publication["reference_ns"]
                    or payload[0].get("observation") != publication.get("observation")):
                errors.append("Publication and raw observation identities/payload differ")
        if not publication.get("written") or not publication.get("accepted"):
            errors.append(f"Unwritten publication: {publication['attempt_id']}")
            continue
        index = publication.get("bag_message_index", 0) - 1
        if not 0 <= index < len(bags):
            errors.append("Publication bag linkage missing")
            continue
        topic, message_type, payload = bags[index]
        if (topic != publication["topic"] or message_type != publication["type"]
                or len(payload) != publication["payload_bytes"]):
            errors.append("Publication payload linkage mismatch")
        expected = publication.get("payload_sha256")
        if expected is not None and hashlib.sha256(payload).hexdigest() != expected:
            errors.append("Publication payload checksum mismatch")
    offered = Counter(row["topic"] for row in run["publications"])
    if offered != bag_counts:
        errors.append("Output source capture and closed bag counts differ")
    topic_counts = completion.get("outputs", {}).get("topics", {})
    for topic, count in topic_counts.items():
        if (any(count.get(field) != offered[topic] for field in ("offered", "accepted", "written", "readback"))
                or count.get("unwritten") != 0):
            errors.append("Completion output accounting differs from readback")
    frames = reconcile(run, events)
    errors.extend(publication_issues(run["publications"], events, frames))
    errors.extend(frame_supply_issues(run, frames, events))
    if any(row.get("disposition") in (None, "dequeued", "enqueued") for row in frames.values()):
        errors.append("Frame selection has an unresolved terminal disposition")
    errors = sorted(set(errors))
    return {"schema_version": 1, "complete": not errors, "issues": errors,
            "diagnostic_events": len(events), "output_messages": len(bags)}, events, frames
