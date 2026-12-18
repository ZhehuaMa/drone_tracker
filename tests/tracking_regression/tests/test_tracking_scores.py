"""Exercise exact frame joins and separate present and absent scores."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tracking_scores import add_metrics, score_frames


def case():
    labels = [{'fixture_frame_id': index, 'source_frame_id': index + 120, 'label_frame_index': index,
               'relative_us': index * 1_000, 'bbox_xyxy_inclusive': [0, 0, 0, 0] if present else None}
              for index, present in enumerate([True, True, False, True, True, True, False])]
    inputs = [{**row, 'frame_time_us': 100_000 + row['relative_us'], 'supplied': True,
               'destination': 'skipped' if index == 1 else 'selected'} for index, row in enumerate(labels)]
    events = []
    for frame in inputs:
        index = frame['fixture_frame_id']
        if frame['destination'] == 'skipped':
            continue
        time_us = frame['frame_time_us']
        event = {'frame_time_us': time_us, 'version': 2, 'flags': 4, 'counts': [0],
                 'run_id': 1, 'round_id': 1, 'update_id': index + 1,
                 'prediction_us': time_us, 'reason_id': 0, 'values': [index + 1, time_us * 1000],
                 'mono_ns': time_us * 1000 + 2_000_000}
        events.append({**event, 'type': 'UpdateEnd', 'flags': event['flags'] | 256})
        if index == 3:
            events.append({**event, 'type': 'ObservationSuppressed', 'prediction_us': time_us + 50_000})
            continue
        # A width of 0.5 or 0.75 fully inside the one-pixel label gives exact cutoffs.
        width = .5 if index == 0 else .75 if index == 4 else 1
        flags = event['flags'] | (0 if index in (5, 6) else 16)
        box = [.5, .5, width, 1] if index != 5 else [0, 0, 0, 0]
        events.append({**event, 'type': 'ObservationBbox', 'flags': flags, 'observation_values': box})
        events.append({**event, 'type': 'PublishEnd', 'flags': flags | 128, 'mono_ns': event['mono_ns'] + 1})
    # This OFF notification cannot be scored against any selected frame.
    events.append({**events[-1], 'type': 'ObservationBbox', 'flags': 32768})
    return labels, inputs, events, {'e0_us': 100_000}


class TrackingScoreTests(unittest.TestCase):
    def test_cutoffs_denominators_and_delayed_publication(self):
        rows, issues = score_frames(*case())
        self.assertEqual(issues, [])
        self.assertEqual([row['outcome'] for row in rows], [
            'placed', 'skipped', 'false_track', 'publication_suppressed',
            'placed', 'invalid_box', 'invalid_box',
        ])
        self.assertEqual(rows[0]['source_frame_id'], 120)
        self.assertGreater(rows[0]['publish_end_mono_ns'], 101_000 * 1000)
        self.assertEqual([rows[index]['iou'] for index in (0, 4)], [.50, .75])
        self.assertEqual(rows[4]['center_error_px'], 0)
        report = {'record_complete': True, 'windows': {'full': {}, 'visible': {}}}
        add_metrics(report, rows, {'full': {'start_us': 0, 'end_us': 7000},
                                   'visible': {'start_us': 0, 'end_us': 2000}})
        full = report['windows']['full']
        for key, counts in {
            'visible_frame_success_iou_50': (2, 5),
            'visible_frame_success_iou_75': (1, 5),
            'box_placement_success_iou_50': (2, 2),
            'box_placement_success_iou_75': (1, 2),
            'visible_box_coverage': (2, 5),
            'false_track_rate': (1, 2),
        }.items():
            self.assertEqual((full[key]['numerator'], full[key]['denominator']), counts)
        self.assertEqual(full['acquisition_without_hit_count_iou_75']['value'], 1)
        self.assertEqual(full['acquisition_ms_iou_75']['intervals'][0]['observed_ms'], 2)
        self.assertEqual(full['reacquisition_ms_iou_75']['statistics']['mean'], 1)
        self.assertEqual(full['longest_visible_miss_ms_iou_75']['value'], 2)
        self.assertEqual(report['windows']['visible']['false_track_rate']['reason'], 'no_absent_frames')

    def test_missing_and_ambiguous_evidence(self):
        labels, inputs, events, clock = case()
        payload = next(event for event in events if event['type'] == 'ObservationBbox')
        for altered in (
            [event for event in events if event is not payload],
            [*events, payload],
            [{**event, 'values': [1, 101_000_000]} if event is payload else event for event in events],
        ):
            rows, issues = score_frames(labels, inputs, altered, clock)
            self.assertTrue(issues)
            self.assertEqual(rows[0]['outcome'], 'evidence_missing')
        report = {'record_complete': False, 'windows': {'full': {}}}
        add_metrics(report, rows, {'full': {'start_us': 0, 'end_us': 7000}})
        count = report['windows']['full']['visible_frame_success_iou_50']
        self.assertEqual(count['availability'], 'incomplete')
        self.assertIsNone(count['value'])

    def test_boundary_truncation_and_disjoint_box(self):
        labels, inputs, events, clock = case()
        next(event for event in events if event['type'] == 'ObservationBbox')['observation_values'] = [3, 4, 1, 1]
        rows, issues = score_frames(labels, inputs, events, clock)
        self.assertEqual(issues, [])
        self.assertEqual((rows[0]['outcome'], rows[0]['iou']), ('misplaced_box', 0))
        report = {'record_complete': True, 'windows': {'full': {}, 'inner': {}}}
        add_metrics(report, rows, {'full': {'start_us': 0, 'end_us': 7000},
                                   'inner': {'start_us': 500, 'end_us': 1500}})
        interval = report['windows']['inner']['acquisition_ms_iou_50']['intervals'][0]
        self.assertTrue(interval['left_truncated'])
        self.assertTrue(interval['right_truncated'])
        self.assertIsNone(interval['hit_us'])
        self.assertEqual(interval['observed_ms'], 1)
