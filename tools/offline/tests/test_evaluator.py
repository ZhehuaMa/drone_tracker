"""Deterministic arithmetic, integrity, scoring, isolation, and report checks."""
import copy
from contextlib import closing
from contextlib import redirect_stderr
import io
import hashlib
import json
from pathlib import Path
import sqlite3
import struct
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from evaluate import evaluate, main
from events import EVENT, reconcile, standalone_observations
from integrity import HEADER, validate, pair_issues, publication_issues, catchup_issues
from interpolation import interpolate
from metrics import compute, distribution
from records import read_run, sha256
from report import write_json, write_report
from scoring import geometry, score


def label(index, time, box):
    return dict(frame_index=index, frame_id=index + 1, time_ns=time, box=box, target="balloon", width=200,
                height=200, known_cut=False)


def fixture(root):
    root.mkdir()
    (root / "diagnostics").mkdir(); (root / "outputs").mkdir()
    def record(kind, payload):
        header = HEADER.pack(0x44544731, 2, kind, len(payload), 0, 0x01020304)
        crc = zlib.crc32(payload) ^ zlib.crc32(header)
        return HEADER.pack(0x44544731, 2, kind, len(payload), crc, 0x01020304) + payload
    def event(kind, seq):
        values = [0] * 45
        values[:10] = [2, 256, kind, 0, 0, 3, 7, 0, seq, 1000 + seq]
        if kind == 0:
            values[40] = 3  # RunStart.values[6]: current standalone-box protocol.
        return EVENT.pack(*values)
    raw = record(1, event(0, 1) + event(1, 2)) + record(3, struct.pack("<I", 1))
    raw += record(2, struct.pack("<12Q", len(raw), 9999, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0))
    (root / "diagnostics" / "0.dtd").write_bytes(raw)
    with closing(sqlite3.connect(root / "outputs" / "0.db3")) as database:
        database.execute("CREATE TABLE topics(id INTEGER, name TEXT, type TEXT)")
        database.execute("CREATE TABLE messages(id INTEGER, topic_id INTEGER, data BLOB)")
    (root / "outputs" / "metadata.yaml").write_text("rosbag2_bagfile_information:\n  message_count: 0\n")
    run = dict(schema_version=1, program_sha256="a" * 64, diagnostic_run_id=7,
               video=dict(sha256="b" * 64, width=2, height=2, frame_count=1, ending_ns=1000000000),
               clock=dict(monotonic_origin_ns=10000000, epoch_origin_ns=10000000000, source_origin_ns=20000000000))
    write_json(root / "run.json", run)
    write_json(root / "preparation.json", dict(schema_version=1, complete=True, begin_ns=1, end_ns=2,
               cached_frames=1, cached_bytes=4, resident_bytes=20, peak_resident_bytes=30, available_memory_before_bytes=100))
    (root / "frames.jsonl").write_text(json.dumps(dict(schema_version=1, frame_id=1, frame_index=0,
        relative_ns=0, rebased_ns=10000000000, width=2, height=2)) + "\n")
    (root / "replay.jsonl").write_text(json.dumps(dict(schema_version=1, kind="frame", frame_id=1,
        planned_ns=10000000, attempt_ns=10000000, completion_ns=10000001, lateness_ns=0, enqueued=False)) + "\n")
    (root / "publications.jsonl").write_text("")
    write_json(root / "frame-dispositions.json", [dict(frame_id=1, round_id=0, disposition="inactive")])
    seal(root)


def seal(root):
    hashes = {str(path.relative_to(root)): sha256(path) for path in root.rglob("*")
              if path.is_file() and path.name != "completion.json"}
    write_json(root / "completion.json", dict(schema_version=1, complete=True, exit_code=0, reason="eof", file_sha256=hashes))


class GeometryTests(unittest.TestCase):
    def test_size_and_aspect_interpolation(self):
        labels = [label(0, 1000, [100, 50, 140, 90]), label(1, 1040, [120, 60, 180, 140])]
        actual = interpolate(labels, 1020)
        self.assertEqual(actual["box"], [110, 55, 160, 115])
        self.assertEqual(actual["weight"], 0.5)
        self.assertEqual(actual["policy_version"], 1)

    def test_visibility_range_cut_and_missing_support(self):
        labels = [label(0, 1000, [1, 1, 2, 2]), label(1, 1040, None)]
        self.assertEqual(interpolate(labels, 1020)["reason"], "visibility_transition_unresolved")
        self.assertEqual(interpolate(labels, 1050)["reason"], "outside_label_range")
        self.assertEqual(interpolate(labels, 1000)["classification"], "exact")
        labels[0]["box"] = None
        self.assertEqual(interpolate(labels, 1020)["classification"], "interpolated_absent")
        labels[1]["known_cut"] = True
        self.assertEqual(interpolate(labels, 1020)["reason"], "known_cut")
        labels[1]["frame_index"] = 2
        self.assertEqual(interpolate(labels, 1020)["reason"], "missing_adjacent_label")

    def test_one_pixel_and_floating_geometry(self):
        self.assertEqual(geometry([3, 4, 4, 5], [3, 4, 4, 5]), (1, 0))
        self.assertEqual(geometry([0.25, 0.5, 2.25, 2.5], [0.25, 0.5, 2.25, 2.5]), (1, 0))
        self.assertEqual(geometry([0, 0, 2, 1], [0, 0, 1, 1])[0], 0.50)
        self.assertEqual(geometry([0, 0, 4, 1], [0, 0, 3, 1])[0], 0.75)


class EvidenceTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.directory = Path(self.temporary.name)
        self.run = self.directory / "run"
        fixture(self.run)

    def tearDown(self):
        self.temporary.cleanup()

    def test_integrity_and_deterministic_readonly_report(self):
        before = {str(path.relative_to(self.run)): sha256(path) for path in self.run.rglob("*") if path.is_file()}
        self.assertTrue(validate(read_run(self.run))[0]["complete"])
        for name in ("eval1", "eval2"):
            self.assertEqual(evaluate(self.run, self.directory / name), 0)
        for name in ("metrics.json", "integrity.json", "frames.csv", "observations.csv", "analysis.json", "report.md"):
            self.assertEqual((self.directory / "eval1" / name).read_bytes(), (self.directory / "eval2" / name).read_bytes())
        self.assertEqual(before, {str(path.relative_to(self.run)): sha256(path) for path in self.run.rglob("*") if path.is_file()})
        with self.assertRaises(ValueError):
            evaluate(self.run, self.directory / "eval1")
        with self.assertRaises(ValueError):
            evaluate(self.run, self.run / "evaluation")

    def test_relocated_run_has_no_model_or_media_dependency(self):
        run = read_run(self.run)
        run["run"]["models"] = {"detector": {"path": "/missing/model.rknn", "sha256": "c" * 64}}
        write_json(self.run / "run.json", run["run"]); seal(self.run)
        self.assertEqual(evaluate(self.run, self.directory / "evaluation"), 0)

    def test_cross_run_and_model_override_arguments_are_rejected(self):
        for extra in (["candidate-run"], ["--model", "other.rknn"], ["--baseline", "another-run"]):
            with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as caught:
                main([str(self.run), "--output", str(self.directory / "new"), *extra])
            self.assertEqual(caught.exception.code, 2)
        self.assertFalse((self.directory / "new").exists())

    def test_changed_file_and_partial_diagnostics_are_incomplete(self):
        path = self.run / "diagnostics" / "0.dtd"
        path.write_bytes(path.read_bytes()[:-3])
        integrity = validate(read_run(self.run))[0]
        self.assertFalse(integrity["complete"])
        self.assertTrue(any("Changed evidence" in reason for reason in integrity["issues"]))
        self.assertTrue(any("CRC" in reason or "end missing" in reason for reason in integrity["issues"]))

    def test_observation_protocol_selection(self):
        def run(marker):
            return [dict(type="RunStart", version=2, values=[0] * 6 + [marker])]
        for marker in (0, 2):
            self.assertFalse(standalone_observations(run(marker)))
        self.assertTrue(standalone_observations(run(3)))
        with self.assertRaisesRegex(ValueError, "Unknown observation protocol"):
            standalone_observations(run(77))

    def test_unknown_version_rejected(self):
        manifest = read_run(self.run)["run"]; manifest["schema_version"] = 99
        write_json(self.run / "run.json", manifest)
        with self.assertRaisesRegex(ValueError, "Unsupported"):
            read_run(self.run)

    def test_timed_supply_requires_exact_frame_conservation_and_clock(self):
        run = read_run(self.run)
        run["replay"].append(dict(run["replay"][0]))
        self.assertIn("Frame timed-supply conservation failed", validate(run)[0]["issues"])
        run["replay"] = []
        self.assertIn("Frame timed-supply conservation failed", validate(run)[0]["issues"])
        run = read_run(self.run)
        run["replay"][0]["planned_ns"] += 1
        self.assertTrue(any("supply clock" in issue for issue in validate(run)[0]["issues"]))

    def test_raw_publication_outcome_identity_and_reverse_linkage(self):
        frame = dict(frame_id=1, rebased_ns=10000000000, round_id=1, disposition="selected")
        publication = dict(type="vision_msgs/msg/Detection2D", attempt_id=1, control=False,
            success=True, valid=True, run_id=7, round_id=1, capture_id=1, update_id=2, request_id=3,
            frame_time_us=10000000, observation_id=4, start_ns=110, end_ns=130)
        def event(kind, mono, flags=16, duration=0):
            return dict(type=kind, mono_ns=mono, flags=flags, duration_ns=duration,
                run_id=7, round_id=1, capture_id=1, update_id=2, request_id=3,
                frame_time_us=10000000, values=[4] + [0] * 6)
        events = [event("ObservationBbox", 90), event("PublishStart", 100), event("PublishEnd", 140, 128, 20)]
        self.assertEqual(publication_issues([publication], events, {1: frame}), [])
        for field, value in (("success", False), ("end_ns", 131), ("update_id", 99), ("capture_id", 99)):
            changed = dict(publication, **{field: value})
            self.assertTrue(publication_issues([changed], events, {1: frame}), field)
        self.assertTrue(publication_issues([], events, {1: frame}))
        self.assertTrue(publication_issues([publication, publication], events, {1: frame}))
        events.insert(0, dict(type="RunStart", version=2, values=[0] * 6 + [3]))
        for row in events[1:]:
            row.update(flags=row["flags"] | 4, counts=[0], values=[4, frame["rebased_ns"]])
        self.assertEqual(publication_issues([publication], events, {1: frame}), [])
        events[-1]["values"][1] += 1000
        issues = publication_issues([publication], events, {1: frame})
        self.assertTrue(any("differs from capture time" in issue for issue in issues))

    def test_duplicate_and_missing_event_identities(self):
        source = self.run / "diagnostics" / "0.dtd"
        duplicate = self.run / "diagnostics" / "duplicate.dtd"
        duplicate.write_bytes(source.read_bytes()); seal(self.run)
        issues = validate(read_run(self.run))[0]["issues"]
        self.assertTrue(any("duplicate" in issue.lower() for issue in issues))
        duplicate.unlink()
        data = bytearray(source.read_bytes())
        struct.pack_into("<H", data, HEADER.size + EVENT.size + 4, 7)
        header = HEADER.pack(0x44544731, 2, 1, 2 * EVENT.size, 0, 0x01020304)
        crc = zlib.crc32(data[HEADER.size:HEADER.size + 2 * EVENT.size]) ^ zlib.crc32(header)
        data[:HEADER.size] = HEADER.pack(0x44544731, 2, 1, 2 * EVENT.size, crc, 0x01020304)
        source.write_bytes(data); seal(self.run)
        issues = validate(read_run(self.run))[0]["issues"]
        self.assertTrue(any("Unpaired UpdateStart" in issue for issue in issues))

    def test_replaced_unstarted_request_and_failed_topic_are_separate(self):
        run = read_run(self.run); m0 = run["run"]["clock"]["monotonic_origin_ns"]
        events = []
        for kind, request, flags, reason in (("RequestDecision", 1, 128, "None"),
                ("RequestCancel", 1, 0, "Superseded"), ("RequestDecision", 2, 128, "None")):
            events.append(dict(type=kind, reason=reason, mono_ns=m0 + len(events), flags=flags,
                producer_id=0, producer_seq=len(events) + 1, run_id=7, round_id=1, update_id=1,
                request_id=request, values=[2, 0, 0, 0, 0, 0, 0], counts=[0] * 4, duration_ns=0))
        run["publications"] = [dict(type="vision_msgs/msg/Detection2D", control=False, success=False,
            start_ns=m0 + 1, end_ns=m0 + 2, capture_id=1, observation=[1, 1, 1, 1], valid=True)]
        metrics = compute(run, events, {1: dict(run["frames"][0], disposition="selected", round_id=1)},
            {"complete": True}, {})["windows"]["full"]
        self.assertEqual(metrics["request_superseded_count"]["value"], 1)
        self.assertEqual(metrics["detector_inference_count"]["value"], 0)
        self.assertEqual(metrics["publication_count"]["value"], 0)
        self.assertEqual(metrics["failed_publication_attempt_count"]["value"], 1)

    def test_latency_and_empty_population(self):
        run = read_run(self.run)
        clock = run["run"]["clock"]
        frame = dict(run["frames"][0], disposition="selected", round_id=1,
                     supply=dict(attempt_ns=clock["monotonic_origin_ns"] + 10000000, lateness_ns=10000000, enqueued=True))
        publication = dict(type="vision_msgs/msg/Detection2D", control=False, success=True, valid=True,
                           observation=[1, 1, 1, 1], capture_id=1, attempt_id=1, round_id=1,
                           reference_ns=clock["epoch_origin_ns"] + 20000000,
                           start_ns=clock["monotonic_origin_ns"] + 79000000,
                           end_ns=clock["monotonic_origin_ns"] + 80000000)
        run["publications"] = [publication]
        metrics = compute(run, [], {1: frame}, {"complete": True}, {})["windows"]["full"]
        for name, expected in (("frame_age_at_publish_ms", 80), ("input_supply_to_publish_ms", 70),
                               ("prediction_lag_at_publish_ms", 60)):
            self.assertEqual(metrics[name]["value"]["mean"], expected)
        self.assertEqual(metrics["update_count"]["value"], 0)
        self.assertEqual(metrics["update_duration_ms"]["reason"], "no_event")
        run["publications"] = []
        metrics = compute(run, [], {1: frame}, {"complete": True}, {})["windows"]["full"]
        self.assertEqual(metrics["max_no_publication_gap_ms"]["value"], 1000)
        self.assertEqual(metrics["valid_publication_ratio"]["reason"], "empty_denominator")

    def test_nearest_rank_and_incomplete_are_distinct(self):
        self.assertEqual(distribution(list(range(1, 101)), {})["value"]["p95"], 95)
        self.assertEqual(distribution([1], {}, False)["reason"], "incomplete_evidence")

    def test_capture_denominators_include_known_skips(self):
        run = read_run(self.run)
        run["run"]["video"]["ending_ns"] = 1000000000
        frames, labels, publications = {}, [], []
        epoch = run["run"]["clock"]["epoch_origin_ns"]
        for index in range(100):
            time = index * 10000000
            frames[index + 1] = dict(frame_id=index + 1, rebased_ns=epoch + time,
                relative_ns=time, disposition="selected" if index < 80 else "consumer_skipped", round_id=1)
            labels.append(label(index, time, [0, 0, 10, 10]))
            if index < 80:
                publications.append(dict(type="vision_msgs/msg/Detection2D", success=True, control=False,
                    valid=True, capture_id=index + 1, attempt_id=index + 1, observation_id=index + 1,
                    round_id=1, reference_ns=epoch + time,
                    observation=[5, 5, 10, 10] if index < 60 else [100, 100, 10, 10]))
        run["publications"] = publications
        actual, frame_rows, observations = score(run, frames, labels, {"complete": True},
            {"full": {"start_ns": 0, "end_ns": 1000000000}})
        metrics = actual["windows"]["full"]["capture_time"]
        self.assertEqual(metrics["visible_box_coverage"]["value"], 0.8)
        self.assertEqual(metrics["visible_frame_success_iou_50"]["value"], 0.6)
        self.assertEqual(metrics["box_placement_success_iou_50"]["value"], 0.75)
        self.assertEqual(metrics["false_track_rate"]["reason"], "empty_denominator")
        self.assertEqual(len(frame_rows), 100)
        self.assertEqual(observations, [])

    def test_round_and_subwindow_intervals_preserve_original_boundaries(self):
        run = read_run(self.run)
        run["run"]["video"]["ending_ns"] = 4000000000
        epoch = run["run"]["clock"]["epoch_origin_ns"]
        labels = [label(index, index * 1000000000, [0, 0, 10, 10]) for index in range(4)]
        frames = {index + 1: dict(frame_id=index + 1, relative_ns=row["time_ns"],
            rebased_ns=epoch + row["time_ns"], round_id=1 if index == 0 else 2 if index >= 2 else 0,
            disposition="consumer_skipped" if index != 1 else "inactive") for index, row in enumerate(labels)}
        actual, _, _ = score(run, frames, labels, {"complete": True}, {
            "full": dict(start_ns=0, end_ns=4000000000),
            "partial": dict(start_ns=500000000, end_ns=3500000000)})
        intervals = actual["windows"]["full"]["capture_time"]["acquisition_intervals_iou_50"]["value"]
        self.assertEqual([(row["round_id"], row["observed_lower_bound_ms"]) for row in intervals],
                         [(1, 1000), (2, 2000)])
        self.assertEqual(intervals[0]["ending"], "round_boundary")
        partial = actual["windows"]["partial"]["capture_time"]["acquisition_intervals_iou_50"]["value"]
        self.assertEqual(partial[0]["onset_ns"], 0)
        self.assertEqual(partial[0]["observed_lower_bound_ms"], 500)
        self.assertTrue(partial[0]["left_truncated"])
        labels[1]["box"] = None
        frames[2]["round_id"] = frames[3]["round_id"] = frames[4]["round_id"] = 1
        actual, _, _ = score(run, frames, labels, {"complete": True}, {
            "return": dict(start_ns=2500000000, end_ns=3500000000)})
        returning = actual["windows"]["return"]["capture_time"]["acquisition_intervals_iou_50"]["value"][0]
        self.assertEqual(returning["kind"], "reacquisition")
        self.assertEqual(returning["onset_ns"], 2000000000)
        self.assertTrue(returning["left_truncated"])

    def test_capture_rows_separate_suppression_skips_misplacement_and_missing_evidence(self):
        run = read_run(self.run)
        epoch = run["run"]["clock"]["epoch_origin_ns"]
        labels = [label(index, index * 10000000, [0, 0, 10, 10]) for index in range(5)]
        run["frames"] = [dict(frame_id=index + 1, rebased_ns=epoch + row["time_ns"],
            relative_ns=row["time_ns"]) for index, row in enumerate(labels)]
        run["dispositions"] = [dict(frame_id=index + 1, round_id=1,
            disposition="consumer_skipped" if index == 1 else "selected") for index in range(5)]
        frames = reconcile(run, [dict(type="ObservationSuppressed", capture_id=1, run_id=7,
            round_id=1, update_id=1, mono_ns=10, reason="RepeatedTime")])
        for index, box in ((2, [100, 100, 10, 10]), (3, [0, 0, 0, 0])):
            run["publications"].append(dict(type="vision_msgs/msg/Detection2D", success=True,
                control=False, valid=index == 2, capture_id=index + 1, attempt_id=index + 1,
                observation_id=index + 1, round_id=1, reference_ns=epoch + labels[index]["time_ns"],
                observation=box))
        actual, rows, _ = score(run, frames, labels, {"complete": True},
            {"full": dict(start_ns=0, end_ns=1000000000)})
        self.assertEqual([row["status"] for row in rows], ["suppressed_publication", "consumer_skipped",
            "misplaced_output", "invalid_output", "missing_evidence"])
        self.assertFalse(rows[2]["placement_iou_50"])
        self.assertEqual(actual["windows"]["full"]["capture_time"]["visible_box_coverage"]["availability"], "unavailable")

    def test_selected_not_consumed_uses_exact_completed_update_evidence(self):
        run = read_run(self.run)
        run_id = 37096915479527
        frame_id, update_id = 597, 575
        relative_ns = 9930155555
        run["run"]["diagnostic_run_id"] = run_id
        run["run"]["video"]["ending_ns"] = 10013477777
        epoch = run["run"]["clock"]["epoch_origin_ns"]
        run["frames"] = [dict(frame_id=frame_id, rebased_ns=epoch + relative_ns,
                              relative_ns=relative_ns)]
        run["dispositions"] = [dict(frame_id=frame_id, round_id=1, disposition="selected")]
        completed = dict(type="UpdateEnd", run_id=run_id, round_id=1, capture_id=frame_id,
            update_id=update_id, mono_ns=6451430118594, flags=12, reason="NanoJump")
        skipped = dict(type="PublishSkipped", run_id=run_id, round_id=1, capture_id=frame_id,
            update_id=update_id, mono_ns=6451430121005, flags=0, reason="NotConsumed")
        windows = {"full": dict(start_ns=0, end_ns=10013477777)}

        for box in ([0, 0, 10, 10], None):
            with self.subTest(visible=box is not None):
                labels = [label(596, relative_ns, box)]
                frames = reconcile(run, [completed, skipped])
                metrics, rows, observations = score(run, frames, labels, {"complete": True}, windows)
                self.assertEqual(rows[0]["status"], "selected_not_consumed")
                self.assertEqual(rows[0]["disposition"], "selected")
                self.assertEqual(rows[0]["publication_skip"][0]["update_id"], update_id)
                self.assertFalse(rows[0]["valid"])
                self.assertIsNone(rows[0]["iou"])
                self.assertEqual(observations, [])
                metric = "visible_frame_success_iou_50" if box else "false_track_rate"
                self.assertEqual(metrics["windows"]["full"]["capture_time"][metric]["value"], 0)

        labels = [label(596, relative_ns, [0, 0, 10, 10])]
        invalid_pairs = [
            [skipped],
            [dict(completed, flags=12 | 256), skipped],
            [completed, dict(skipped, update_id=update_id + 1)],
            [completed, dict(skipped, capture_id=frame_id + 1)],
            [completed, dict(skipped, round_id=2)],
            [completed, dict(skipped, run_id=run_id + 1)],
            [dict(completed, round_id=2), dict(skipped, round_id=2)],
            [dict(completed, run_id=run_id + 1), dict(skipped, run_id=run_id + 1)],
            [completed, dict(skipped, reason="Stopped")],
            [completed, dict(skipped, mono_ns=completed["mono_ns"] - 1)],
        ]
        for events in invalid_pairs:
            with self.subTest(events=events):
                frames = reconcile(run, events)
                metrics, rows, _ = score(run, frames, labels, {"complete": True}, windows)
                self.assertEqual(rows[0]["status"], "missing_evidence")
                self.assertEqual(metrics["windows"]["full"]["capture_time"]
                                 ["visible_box_coverage"]["availability"], "unavailable")

        run["dispositions"][0]["disposition"] = "consumer_skipped"
        frames = reconcile(run, [completed, skipped])
        _, rows, _ = score(run, frames, labels, {"complete": True}, windows)
        self.assertEqual(rows[0]["status"], "consumer_skipped")

    def test_calls_crossing_window_keep_full_duration_and_catchup_counts(self):
        run = read_run(self.run)
        m0 = run["run"]["clock"]["monotonic_origin_ns"]
        def event(kind, offset, **extra):
            return dict(type=kind, reason="None", mono_ns=m0 + offset, flags=128,
                        producer_id=0, producer_seq=offset, run_id=7, round_id=1, update_id=1,
                        request_id=0, values=[0] * 7, counts=[0] * 4, duration_ns=0, **extra)
        events = [event("UpdateStart", 50000000), event("UpdateEnd", 438000000)]
        events.append(event("InitializeEnd", 55000000))
        summary = event("CatchupEnd", 60000000); summary["counts"] = [24, 22, 2, 0]; summary["duration_ns"] = 5000000
        events.append(summary)
        metrics = compute(run, events, {1: dict(run["frames"][0], disposition="inactive")}, {"complete": True},
            {"windows": {"short": {"start_ns": 0, "end_ns": 100000000}}})["windows"]["short"]
        self.assertEqual(metrics["update_duration_ms"]["value"]["mean"], 388)
        self.assertTrue(metrics["update_duration_ms"]["samples"][0]["finishes_after_window"])
        self.assertEqual(metrics["catchup_step_count"]["value"], 24)
        self.assertEqual(metrics["catchup_step_success_count"]["value"], 22)
        self.assertEqual(metrics["catchup_step_failure_count"]["value"], 2)

    def test_catchup_windows_join_the_actual_phase_and_keep_crossing_calls(self):
        run = read_run(self.run)
        m0 = run["run"]["clock"]["monotonic_origin_ns"]
        def event(kind, offset, **extra):
            row = dict(type=kind, reason="None", mono_ns=m0 + offset, flags=128,
                producer_id=0, producer_seq=offset, run_id=7, round_id=1, update_id=1,
                request_id=1, values=[0] * 7, counts=[0] * 4, duration_ns=0)
            row.update(extra)
            return row
        events = [event("InitializeEnd", 90000000),
                  event("CatchupStep", 110000000, duration_ns=20000000),
                  event("CatchupEnd", 110000000, counts=[1, 1, 0, 0])]
        metrics = compute(run, events, {}, {"complete": True}, {
            "windows": {"short": dict(start_ns=0, end_ns=100000000)}})["windows"]["short"]
        self.assertEqual(metrics["catchup_attempt_count"]["value"], 1)
        for name in ("catchup_duration_ms", "catchup_step_duration_ms"):
            self.assertEqual(metrics[name]["value"]["mean"], 20)
            self.assertTrue(metrics[name]["samples"][0]["finishes_after_window"])
        self.assertEqual(catchup_issues(events), [])
        self.assertTrue(catchup_issues(events[1:]))
        broken = copy.deepcopy(events)
        broken[-1]["counts"] = [24, 22, 2, 0]
        self.assertTrue(catchup_issues(broken))
        events[-1]["counts"] = [0, 0, 0, 0]
        metrics = compute(run, [events[0], events[-1]], {}, {"complete": True}, {})["windows"]["full"]
        self.assertEqual(metrics["catchup_attempt_count"]["value"], 0)
        self.assertEqual(metrics["catchup_duration_ms"]["reason"], "no_event")

    def test_unrecovered_clear_stops_at_its_round_end(self):
        run = read_run(self.run)
        run["run"]["video"]["ending_ns"] = 4000000000
        m0 = run["run"]["clock"]["monotonic_origin_ns"]
        def event(kind, offset):
            return dict(type=kind, reason="NoTarget", mono_ns=m0 + offset, flags=1024,
                producer_id=0, producer_seq=offset, run_id=7, round_id=1, update_id=1,
                request_id=0, values=[0] * 7, counts=[0] * 4, duration_ns=0)
        events = [event("Decision", 500000000), event("RoundEnd", 1000000000)]
        metrics = compute(run, events, {}, {"complete": True}, {
            "windows": {"short": dict(start_ns=0, end_ns=750000000)}})["windows"]
        full = metrics["full"]["recovery_latency_ms"]["unrecovered"][0]
        self.assertEqual(full["wait_lower_bound_ms"], 500)
        self.assertEqual(full["ending"], "round_end")
        self.assertFalse(full["right_truncated"])
        short = metrics["short"]["recovery_latency_ms"]["unrecovered"][0]
        self.assertEqual(short["wait_lower_bound_ms"], 250)
        self.assertEqual(short["ending"], "window_end")
        self.assertTrue(short["right_truncated"])

    def test_prediction_uses_reference_labels_despite_delayed_publication(self):
        run = read_run(self.run); epoch = run["run"]["clock"]["epoch_origin_ns"]
        labels = [label(0, 1000000000, [100, 50, 140, 90]), label(1, 1040000000, [120, 60, 180, 140])]
        frames = {row["frame_id"]: dict(frame_id=row["frame_id"], rebased_ns=epoch + row["time_ns"],
            relative_ns=row["time_ns"], disposition="selected", round_id=1) for row in labels}
        run["publications"] = [dict(type="vision_msgs/msg/Detection2D", success=True, control=False, valid=True,
            capture_id=1, attempt_id=1, observation_id=1, round_id=1, reference_ns=epoch + 1020000000,
            end_ns=run["run"]["clock"]["monotonic_origin_ns"] + 1080000000, observation=[135, 85, 50, 60])]
        metrics, frame_rows, predictions = score(run, frames, labels, {"complete": True},
            {"full": {"start_ns": 0, "end_ns": 1100000000}})
        self.assertEqual(len(predictions), 1)
        self.assertEqual(predictions[0]["box"], [110, 55, 160, 115])
        self.assertEqual(predictions[0]["iou"], 1)
        self.assertEqual(predictions[0]["bounding_frame_ids"], [1, 2])
        error = metrics["windows"]["full"]["predicted_observations"]["center_error_px"]
        self.assertEqual(error["value"]["mean"], 0)
        self.assertEqual(error["unit"], "pixels")
        self.assertEqual(error["sample_count"], 1)
        self.assertEqual(error["population"], "valid predicted boxes on scorable visible references")
        self.assertEqual(frame_rows[0]["status"], "capture_time_unavailable")
        self.assertIsNone(metrics["windows"]["full"]["capture_time"]["visible_box_coverage"]["value"])
        report = self.directory / "prediction-report"
        report.mkdir()
        write_report(report, {}, {"complete": True, "issues": []}, {"accuracy": metrics}, frame_rows, predictions)
        text = (report / "report.md").read_text()
        self.assertIn("Predicted center error:", text)
        self.assertIn("valid predicted boxes on scorable visible references", text)


if __name__ == "__main__":
    unittest.main()
