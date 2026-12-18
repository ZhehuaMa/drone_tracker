"""Score verified single-balloon labels against capture-time box publications."""

from collections import defaultdict
from itertools import groupby
import math

import metrics


SCORING_VERSION = 1
FRAME_SCORES = 'frame-scores.csv'
CUTOFFS = (('50', .50), ('75', .75))
FRAME_TIME_KNOWN = 4
BOX_VALID = 16
COMPLETE = 128
CONSUMED = 256
CONTROL_OBSERVATION = 32768
SCORE_EVENTS = {'UpdateEnd', 'ObservationBbox', 'PublishEnd', 'ObservationSuppressed'}
FIELDS = (
    'scoring_version', 'fixture_frame_id', 'source_frame_id', 'label_frame_index', 'relative_us',
    'target_present', 'bbox_xyxy_inclusive', 'published_cxcywh', 'observation_id', 'publish_end_mono_ns',
    'outcome', 'iou', 'center_error_px', 'hit_iou_50', 'hit_iou_75',
)


def _geometry(label, published):
    x1, y1, right, bottom = label
    x2, y2 = right + 1, bottom + 1
    cx, cy, width, height = published
    px1, px2 = cx - width / 2, cx + width / 2
    py1, py2 = cy - height / 2, cy + height / 2
    intersection = max(0, min(x2, px2) - max(x1, px1)) * max(0, min(y2, py2) - max(y1, py1))
    union = (x2 - x1) * (y2 - y1) + width * height - intersection
    return intersection / union, math.hypot(cx - (x1 + x2) / 2, cy - (y1 + y2) / 2)


def _publication(row, events, frame_time):
    updates = events['UpdateEnd']
    payloads = events['ObservationBbox']
    calls = events['PublishEnd']
    suppressed = events['ObservationSuppressed']
    if len(updates) != 1:
        raise ValueError('expected exactly one update outcome')
    update = updates[0]
    if not update['flags'] & CONSUMED:
        if payloads or calls or suppressed:
            raise ValueError('publication evidence for an unconsumed frame')
        return 'not_consumed'
    identity = (update['run_id'], update['round_id'], update['update_id'])
    for event in payloads + calls + suppressed:
        if event['version'] != 2 or event['counts'][0] != 0 or (
                event['run_id'], event['round_id'], event['update_id']) != identity:
            raise ValueError('publication evidence does not describe this capture-time update')
    if len(suppressed) == 1 and not payloads and not calls:
        # score_frames already joined this event by frame_time_us. Older writers
        # recorded processing time in prediction_us even for standalone boxes.
        return 'publication_suppressed'
    if suppressed or len(payloads) != 1 or len(calls) != 1:
        raise ValueError('missing or ambiguous publication evidence')
    payload, call = payloads[0], calls[0]
    observation_id, stamp = payload['values'][:2]
    if (observation_id <= 0 or stamp != frame_time * 1000 or call['values'][:2] != [observation_id, stamp]
            or not call['flags'] & COMPLETE or call['reason_id'] != 0
            or call['mono_ns'] < payload['mono_ns']):
        raise ValueError('publication call and capture-time payload do not match')
    box = payload['observation_values']
    if len(box) != 4 or not all(math.isfinite(value) for value in box):
        raise ValueError('invalid floating-point observation evidence')
    row.update(observation_id=observation_id, publish_end_mono_ns=call['mono_ns'], published_cxcywh=box)
    if not payload['flags'] & BOX_VALID or box[2] <= 0 or box[3] <= 0:
        return 'invalid_box'
    if not row['target_present']:
        return 'false_track'
    row['iou'], row['center_error_px'] = _geometry(row['bbox_xyxy_inclusive'], box)
    for name, cutoff in CUTOFFS:
        row['hit_iou_' + name] = row['iou'] >= cutoff
    return 'placed' if row['hit_iou_50'] else 'misplaced_box'


def score_frames(labels, inputs, events, clock):
    """Join complete evidence by integer frame timestamp, in fixture frame order."""
    frame_inputs = {row['fixture_frame_id']: row for row in inputs}
    valid_times = {row['frame_time_us'] for row in inputs if row['supplied']}
    issues = []
    if len(labels) != len(inputs) or len(frame_inputs) != len(inputs):
        issues.append('label and replay frame inventories differ')
    evidence = defaultdict(lambda: defaultdict(list))
    for event in events:
        if event['type'] not in SCORE_EVENTS or event['flags'] & CONTROL_OBSERVATION:
            continue
        timestamp = event['frame_time_us']
        if event['flags'] & FRAME_TIME_KNOWN and timestamp in valid_times:
            evidence[timestamp][event['type']].append(event)
        else:
            issues.append(f'{event["type"]}: missing replay frame identity')
    result = []
    for label in labels:
        frame_id = label['fixture_frame_id']
        frame_input = frame_inputs.get(frame_id, {})
        present = label['bbox_xyxy_inclusive'] is not None
        time_us = label['relative_us']
        frame_time = frame_input.get('frame_time_us')
        events_at_frame = evidence.get(frame_time, defaultdict(list))
        row = {'scoring_version': SCORING_VERSION,
               **{key: label[key] for key in ('fixture_frame_id', 'source_frame_id', 'label_frame_index',
                                             'bbox_xyxy_inclusive')},
               'relative_us': time_us, 'target_present': present, 'outcome': 'evidence_missing',
               'hit_iou_50': False if present else None, 'hit_iou_75': False if present else None}
        try:
            if (time_us != frame_input.get('relative_us') or not frame_input.get('supplied')
                    or frame_time != clock['e0_us'] + time_us):
                raise ValueError('missing or inconsistent replay frame time')
            destination = frame_input.get('destination')
            if destination == 'selected':
                row['outcome'] = _publication(row, events_at_frame, frame_time)
            elif destination in ('skipped', 'rejected', 'residual') and not events_at_frame:
                row['outcome'] = destination
            else:
                raise ValueError('missing or inconsistent frame disposition')
        except ValueError as error:
            issues.append(f'fixture frame {frame_id}: {error}')
        result.append(row)
    return result, issues


def _descriptor(window, unit, count, complete, unavailable=None, **fields):
    result = metrics._descriptor(window, unit, count, complete, **fields)
    if complete and unavailable is not None:
        result.update(availability='not_applicable', reason=unavailable)
    return result


def _ratio(window, successes, total, complete, reason):
    return _descriptor(window, 'ratio', total, complete, reason if not total else None,
                       value=successes / total if total else None, numerator=successes, denominator=total)


def _intervals(rows, duration, predicate):
    offset = 0
    for relevant, group in groupby(rows, predicate):
        frames = list(group)
        offset += len(frames)
        if relevant:
            yield frames, rows[offset]['relative_us'] if offset < len(rows) else duration


def _window_intersection(start, end, window):
    return max(start, window['start_us']), min(end, window['end_us'])


def _score_intervals(rows, duration, window, hit, complete, has_visible_frames):
    segments = {'acquisition': [], 'reacquisition': []}
    for number, (visible, end) in enumerate(_intervals(rows, duration, lambda row: row['target_present'])):
        onset = visible[0]['relative_us']
        start_us, end_us = _window_intersection(onset, end, window)
        if start_us >= end_us:
            continue
        first_hit = next((row['relative_us'] for row in visible if row[hit]), None)
        if first_hit is not None and first_hit < start_us:
            continue  # The target had already been acquired at this window's start.
        observed_hit = first_hit if first_hit is not None and first_hit < end_us else None
        segment = {'onset_us': onset, 'start_us': start_us, 'end_us': end_us, 'hit_us': observed_hit,
                   'observed_ms': ((observed_hit if observed_hit is not None else end_us) - start_us) / 1000,
                   'left_truncated': start_us != onset, 'right_truncated': end_us != end or end == duration}
        segments['acquisition' if number == 0 else 'reacquisition'].append(segment)

    result = {}
    for name, intervals in segments.items():
        hits = [interval['observed_ms'] for interval in intervals
                if interval['hit_us'] is not None and not interval['left_truncated']]
        result[name + '_ms'] = _descriptor(
            window, 'ms', len(hits), complete, 'no_observed_acquisition' if not hits else None,
            statistics=metrics.statistics(hits), intervals=intervals)
        result[name + '_without_hit_count'] = _descriptor(
            window, 'count', len(intervals), complete, value=sum(interval['hit_us'] is None for interval in intervals))

    misses = []
    for streak, end in _intervals(rows, duration, lambda row: row['target_present'] and not row[hit]):
        onset = streak[0]['relative_us']
        start_us, end_us = _window_intersection(onset, end, window)
        if start_us < end_us:
            misses.append({'start_us': start_us, 'end_us': end_us, 'duration_ms': (end_us - start_us) / 1000,
                           'left_truncated': start_us != onset, 'right_truncated': end_us != end or end == duration})
    result['longest_visible_miss_ms'] = _descriptor(
        window, 'ms', len(misses), complete, 'no_visible_frames' if not has_visible_frames else None,
        value=max((miss['duration_ms'] for miss in misses), default=0) if has_visible_frames else None,
        intervals=misses)
    return result


def add_metrics(report, rows, windows):
    """Add versioned per-window annotation metrics to the operational report."""
    complete = report['record_complete'] and all(type(row['relative_us']) is int for row in rows)
    report['scoring_version'] = SCORING_VERSION
    for name, bounds in windows.items():
        window = {**bounds, 'boundary': '[start,end)'}
        in_window = [row for row in rows if type(row['relative_us']) is int
                     and window['start_us'] <= row['relative_us'] < window['end_us']]
        present = [row for row in in_window if row['target_present']]
        absent = [row for row in in_window if not row['target_present']]
        boxed = [row for row in present if 'iou' in row]
        false_tracks = sum(row['outcome'] == 'false_track' for row in absent)
        result = report['windows'][name]
        result['visible_frame_count'] = _descriptor(window, 'count', len(present), complete, value=len(present))
        result['absent_frame_count'] = _descriptor(window, 'count', len(absent), complete, value=len(absent))
        result['visible_box_coverage'] = _ratio(window, len(boxed), len(present), complete, 'no_visible_frames')
        result['false_track_rate'] = _ratio(window, false_tracks, len(absent), complete, 'no_absent_frames')
        result['center_error_px'] = _descriptor(
            window, 'pixels', len(boxed), complete, 'no_valid_boxes_on_visible_frames' if not boxed else None,
            statistics=metrics.statistics([row['center_error_px'] for row in boxed]))
        duration = windows['full']['end_us']
        for cutoff, _ in CUTOFFS:
            hit = 'hit_iou_' + cutoff
            successes = sum(row[hit] for row in present)
            result['visible_frame_success_iou_' + cutoff] = _ratio(
                window, successes, len(present), complete, 'no_visible_frames')
            result['box_placement_success_iou_' + cutoff] = _ratio(
                window, successes, len(boxed), complete, 'no_valid_boxes_on_visible_frames')
            # Partial evidence retains per-frame outcomes but cannot define intervals.
            for key, value in _score_intervals(
                    rows if complete else [], duration, window, hit, complete, bool(present)).items():
                result[key + '_iou_' + cutoff] = value
