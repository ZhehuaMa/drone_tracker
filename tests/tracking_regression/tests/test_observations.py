"""Standalone observation payloads and legacy evidence."""
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import collect
import metrics
from test_metrics import event, CLOCK, publication


def standalone_events(control=False, sequence=1, update_id=1):
    """Mirror the production writer's three records per accepted observation."""
    flags = 32768 if control else 4
    update_id = 0 if control else update_id
    stamp = 1000000001 if control else 1000000000
    fields = dict(version=2, update_id=update_id, values=[sequence, stamp],
                  producer_id=3 if control else 0, producer_seq=0, frame_time_us=0 if control else 1000000,
                  reason_id=0)
    rows = [] if control else [event('Output', 9.5, **fields)]
    rows += [event('ObservationBbox', 9.7, **fields, stamp_ns=stamp,
                   flags=flags | (0 if control else 16),
                   observation_values=[0., 0., 0., 0.] if control else [768.5, 480.25, 20.5, 30.25])]
    prefix = 'ControlBbox' if control else 'Publish'
    for milliseconds in (10,):
        rows += [event(prefix + 'Start', milliseconds - .1, **fields, flags=flags),
                 event(prefix + 'End', milliseconds, **fields, flags=flags | 128)]
    return rows


def standalone_protocol(rows):
    return [event('RunStart', 0, version=2, values=[0, 0, 0, 0, 0, 0, 3],
                  producer_id=3, producer_seq=0, frame_time_us=0, reason_id=0)] + rows


def paired_events(control=False, sequence=1, update_id=1):
    rows = standalone_events(control=control, sequence=sequence, update_id=update_id)
    # A historical pair may refer to a later pose time.
    for row in rows:
        row["values"][1] = 1000000001
        if row["type"] == "ObservationBbox":
            row["stamp_ns"] = 1000000001
    update_id = 0 if control else update_id
    fields = dict(version=2, update_id=update_id, values=[sequence, 1000000001],
                  producer_id=0, producer_seq=0, frame_time_us=0, reason_id=0)
    prefix = 'ControlLos' if control else 'LosPublish'
    flags = 32768 if control else 0
    rows += [event('ObservationLos', 9.8, **fields, stamp_ns=1000000001,
                   flags=flags | (0 if control else 16),
                   observation_values=[0., 0., 0., 0.] if control else [0.1, 0.2, 0., 0.]),
             event(prefix + 'Start', 9.9, **fields, flags=flags),
             event(prefix + 'End', 10., **fields, flags=flags | 128)]
    return rows


class ObservationEvidenceTests(unittest.TestCase):
    def test_double_payload_and_version_support(self):
        values = [768.5, 480.25, 20.5, 30.25]
        packed = struct.unpack('<4Q', struct.pack('<4d', *values))
        scalars = [2, 256, metrics.TYPE_NAMES.index('ObservationBbox'), 0, 16, 4,
                   7, 1, 1, 123, 0, 0, 0, 0, 3, 3, 0, 0, 0, 100, 200, 0]
        raw = collect.EVENT.pack(*scalars, *([0.0] * 12), 11, 1000000001, *packed, 0, *([0] * 4))
        decoded = collect.decode_event(raw)
        self.assertEqual(decoded['observation_values'], values)
        self.assertEqual(decoded['stamp_ns'], 1000000001)
        self.assertEqual(decoded['observation_id'], 11)
        with self.assertRaisesRegex(ValueError, 'unsupported version'):
            collect.decode_event(struct.pack('<H', 99) + raw[2:])

    def test_protocol_and_capture_identity(self):
        rows = standalone_protocol(standalone_events())
        rows[0]["values"][6] = 77
        with self.assertRaisesRegex(ValueError, "unknown observation protocol"):
            metrics.compute(rows, [], CLOCK)
        rows[0]["version"] = 99
        with self.assertRaisesRegex(ValueError, "unsupported diagnostic format"):
            metrics.compute(rows, [], CLOCK)
        mixed = standalone_protocol(paired_events())
        self.assertIn("unexpected_standalone_los", {issue["reason"] for issue in metrics.observation_issues(mixed)})
        wrong_source = standalone_protocol(standalone_events())
        wrong_source.append(event("UpdateEnd", 9, version=2, flags=4, update_id=1, frame_time_us=1234567))
        issues = metrics.observation_issues(wrong_source)
        self.assertIn("observation_capture_time_mismatch", {issue["reason"] for issue in issues})
        for change in (dict(frame_time_us=1234567), dict(flags=128), dict(counts=[1])):
            with self.subTest(change=change):
                rows = standalone_protocol(standalone_events())
                rows[-1].update(change)
                result = metrics.compute(rows, [], CLOCK)
                self.assertFalse(result["record_complete"])
                self.assertIn("observation_capture_time_mismatch", {issue["reason"] for issue in result["issues"]})

    def test_frame_call_and_off_do_not_double_frame_fps(self):
        rows = standalone_events()
        rows += [event('ObservationSuppressed', 11, version=2, update_id=2, reason='RepeatedTime')]
        rows += standalone_events(control=True, sequence=2)
        rows = standalone_protocol(rows)
        call = next(row for row in rows if row["type"] == "PublishEnd")
        call.update(prediction_us=1050000, flags=call["flags"] | 8)
        result = metrics.compute(rows, [], CLOCK)
        self.assertTrue(result['record_complete'], result['issues'])
        full = result['windows']['full']
        self.assertEqual(full['publication_count']['value'], 1)
        self.assertEqual(full['valid_publication_ratio']['value'], 1)
        self.assertAlmostEqual(full['prediction_lag_at_publish_ms']['statistics']['mean'], 10.0)
        self.assertEqual(full['observation_suppressed_count']['value'], 1)
        self.assertEqual(full['off_notification_count']['value'], 1)
        self.assertEqual(full['published_float_box']['samples'][0]['box'], [768.5, 480.25, 20.5, 30.25])
        self.assertEqual(full['los_publication_count']['availability'], 'not_applicable')

    def test_format_two_paired_protocol_retains_legacy_los_evidence(self):
        rows = paired_events()
        rows.insert(0, event("RunStart", 0, version=2, values=[0] * 6 + [2]))
        call = next(row for row in rows if row["type"] == "PublishEnd")
        call.update(prediction_us=1005000, flags=call["flags"] | 8)
        result = metrics.compute(rows, [], CLOCK)
        self.assertTrue(result['record_complete'], result['issues'])
        full = result['windows']['full']
        self.assertEqual(full["prediction_lag_at_publish_ms"]["statistics"]["mean"], 5.0)
        self.assertEqual(full['los_publication_count']['value'], 1)
        self.assertEqual(full['los_valid_count']['value'], 1)
        self.assertEqual(full['publication_count']['value'], 1)

    def test_paired_missing_los_never_becomes_standalone(self):
        los_types = {'ObservationLos', 'LosPublishStart', 'LosPublishEnd',
                     'ControlLosStart', 'ControlLosEnd'}
        for control in (False, True):
            for missing in (los_types, {'ObservationLos'},
                            {'ControlLosStart', 'ControlLosEnd'} if control
                            else {'LosPublishStart', 'LosPublishEnd'}):
                with self.subTest(control=control, missing=missing):
                    rows = [row for row in paired_events(control=control)
                            if row['type'] not in missing]
                    result = metrics.compute(rows, [], CLOCK)
                    self.assertFalse(result['record_complete'])
                    self.assertIsNone(result['windows']['full']['los_valid_count']['value'])
                    reasons = collect.qualify(rows, [], CLOCK, {}, {'max_supply_lateness_us': 50000})
                    self.assertTrue(any('observation integrity' in reason for reason in reasons))

    def test_missing_topic_or_payload_prevents_complete_metrics_and_qualification(self):
        for control in (False, True):
            for missing in ({'PublishStart', 'PublishEnd'} if not control else {'ControlBboxStart', 'ControlBboxEnd'},
                            {'ObservationBbox'}):
                with self.subTest(control=control, missing=missing):
                    rows = [row for row in standalone_events(control) if row['type'] not in missing]
                    rows = standalone_protocol(rows)
                    result = metrics.compute(rows, [], CLOCK)
                    self.assertFalse(result['record_complete'])
                    reasons = collect.qualify(rows, [], CLOCK, {}, {'max_supply_lateness_us': 50000})
                    self.assertTrue(any('observation integrity' in reason for reason in reasons))

    def test_duplicate_payload_timestamp_and_context_are_rejected(self):
        rows = standalone_events()
        mutations = [rows + [dict(rows[1])]]
        for field, value in (('stamp_ns', 1000000002), ('update_id', 99), ('observation_values', None)):
            changed = [dict(row) for row in rows]
            changed[1][field] = value
            mutations.append(changed)
        for changed in mutations:
            with self.subTest(changed=changed):
                self.assertFalse(metrics.compute(standalone_protocol(changed), [], CLOCK)['record_complete'])

    def test_control_failure_is_a_separate_outcome(self):
        rows = standalone_protocol(standalone_events(control=True))
        rows[-1].update(reason='PublishException', flags=32768 | 1024)
        result = metrics.compute(rows, [], CLOCK)
        self.assertFalse(result['record_complete'])
        self.assertTrue(any(issue['reason'] == 'control_publication_error' for issue in result['issues']))
        self.assertFalse(rows[-1]['flags'] & 128)

    def test_legacy_has_no_float_evidence(self):
        full = metrics.compute(publication(10, 1), [], CLOCK)['windows']['full']
        self.assertEqual(full['published_float_box']['availability'], 'unavailable')


if __name__ == '__main__':
    unittest.main()
