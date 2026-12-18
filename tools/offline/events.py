"""Preserve numeric diagnostic identities and join exact source/output relationships."""
import struct

TYPES = ("RunStart RunEnd RoundStart RoundEnd Capture FrameSkip FrameSelect UpdateStart UpdateEnd "
         "HistoryAdd HistoryEvict HistoryLookup RequestSkipped RequestDecision DetectStart DetectStage DetectEnd "
         "ResultRead ResultOverwrite RequestCancel Decision InitializeStart InitializeEnd CatchupStep CatchupEnd "
         "Output PublishStart PublishEnd PublishSkipped Timing Gap AbnormalEnd ClockRelation Health JumpComparison "
         "SourceContext ObservationBbox ObservationLos LosPublishStart LosPublishEnd ObservationSuppressed "
         "ControlBboxStart ControlBboxEnd ControlLosStart ControlLosEnd").split()
REASONS = ("None Unknown InvalidInput RepeatedTime Stopped Cleaning PendingOccupied UnreadResult BusyPending "
           "Interval Warmup Termination DriverGap QueueFull LatestSkip NoTarget LowIou YoloJump NanoJump "
           "NoResultTimeout HistoryMiss InitFailed ImagePrepareFailed InferenceException PublishException "
           "NotConsumed BufferFull StorageError SyncError SpaceProtection Incomplete NanoUpdateFailed "
           "Superseded ContextUnavailable RecoveryUnavailable PreviousRound").split()
EVENT = struct.Struct("<HHHHIIQQQQQQIIQQQQQQQQ4f4f4f7Q4I")
FIELDS = ("version byte_length type_id reason_id flags producer_id run_id round_id producer_seq mono_ns "
          "capture_id frame_round_id driver_sequence frame_flags update_id tracker_frame_id request_id "
          "source_update_id source_tracker_frame_id frame_time_us prediction_us duration_ns").split()


def decode_event(payload):
    values = EVENT.unpack(payload)
    row = dict(zip(FIELDS, values[:22]))
    if row["version"] != 2 or row["byte_length"] != 256 or not 0 <= row["producer_id"] < 5:
        raise ValueError("Unsupported diagnostic event format")
    if row["type_id"] >= len(TYPES) or row["reason_id"] >= len(REASONS):
        raise ValueError("Unknown diagnostic event type or reason")
    row.update(type=TYPES[row["type_id"]], reason=REASONS[row["reason_id"]], box=list(values[22:26]),
               other_box=list(values[26:30]), score=values[30], iou=values[31], threshold=values[32],
               highest_score=values[33], values=list(values[34:41]), counts=list(values[41:45]))
    if row["type"] in ("ObservationBbox", "ObservationLos"):
        row["observation"] = list(struct.unpack("<4d", struct.pack("<4Q", *row["values"][2:6])))
    return row


def identity(row, field="update_id"):
    return row["run_id"], row["round_id"], row[field]


def standalone_observations(events):
    """Read the append-only run marker; unmarked format 2 remains paired."""
    for row in events:
        if row["type"] == "RunStart" and row.get("version", 1) == 2:
            marker = row["values"][6]
            if marker not in (0, 2, 3):
                raise ValueError(f"Unknown observation protocol {marker}")
            return marker == 3
    return False


def reconcile(run, events):
    frames = {row["frame_id"]: dict(row, disposition="missing_evidence", round_id=0) for row in run["frames"]}
    completed_updates = {
        (*identity(row), row["capture_id"]): row
        for row in events if row["type"] == "UpdateEnd"
    }
    for row in run["dispositions"]:
        if row["frame_id"] in frames:
            frames[row["frame_id"]].update(row)
    for row in run["replay"]:
        if row.get("kind") == "frame" and row["frame_id"] in frames:
            frames[row["frame_id"]]["supply"] = row
    for row in events:
        if row["type"] in ("FrameSelect", "FrameSkip") and row["capture_id"] in frames:
            frame = frames[row["capture_id"]]
            frame["disposition"] = "selected" if row["type"] == "FrameSelect" else "consumer_skipped"
            frame["round_id"] = row["round_id"]
        elif row["type"] == "ObservationSuppressed" and row["capture_id"] in frames:
            frames[row["capture_id"]].setdefault("suppressed_observations", []).append(
                {key: row[key] for key in ("run_id", "round_id", "update_id", "mono_ns", "reason")})
        elif (row["type"] == "PublishSkipped" and row["reason"] == "NotConsumed"
              and row["capture_id"] in frames):
            frame = frames[row["capture_id"]]
            completed = completed_updates.get((*identity(row), row["capture_id"]))
            if (completed is not None and row["run_id"] == run["run"]["diagnostic_run_id"]
                    and frame["disposition"] == "selected" and frame["round_id"] == row["round_id"]
                    and not completed["flags"] & 256 and completed["mono_ns"] <= row["mono_ns"]):
                frame.setdefault("skipped_publications", []).append(
                    {key: row[key] for key in
                     ("run_id", "round_id", "capture_id", "update_id", "mono_ns", "reason")})
    return frames
