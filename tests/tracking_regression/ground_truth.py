"""Verify one balloon annotation per source frame and persist its fixture mapping."""

from decimal import Decimal
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import re
import subprocess

import common


LABEL_ROWS = 'ground-truth.jsonl'
LABEL_VERSION = 1


def _unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f'duplicate JSON key {key}')
        result[key] = value
    return result


def _read_labels(path, times, width, height):
    boxes = []
    for index, line in enumerate(Path(path).read_text(encoding='utf-8').splitlines()):
        try:
            row = json.loads(line, parse_float=Decimal, object_pairs_hook=_unique_object)
            if not isinstance(row, dict) or type(row.get('frame_index')) is not int or row['frame_index'] != index:
                raise ValueError('frame_index must follow video order from zero')
            if index >= len(times):
                raise ValueError('more labels than decoded video frames')
            stamp = row.get('timestamp_seconds')
            if type(stamp) not in (int, Decimal) or not Decimal(stamp).is_finite() or stamp < 0:
                raise ValueError('timestamp_seconds must be a nonnegative decimal number')
            # The exporter rounds the rational presentation time to the last written digit.
            decimals = -Decimal(stamp).as_tuple().exponent
            if Fraction(stamp) != times[index] and round(times[index], decimals) != Fraction(stamp):
                raise ValueError('timestamp_seconds does not match video presentation time')
            if index and stamp <= previous_stamp:
                raise ValueError('timestamp_seconds repeated or backwards')
            previous_stamp = stamp
            objects = row.get('ground_truth')
            if not isinstance(objects, list) or len(objects) > 1:
                raise ValueError('ground_truth must contain zero or one balloon')
            if objects:
                entry = objects[0]
                if not isinstance(entry, dict) or entry.get('label') != 'balloon':
                    raise ValueError('balloon label required')
                box = entry.get('bbox_xyxy_inclusive')
                _validate_box(box, width, height)
            else:
                box = None
            boxes.append(box)
        except (ValueError, ArithmeticError) as error:
            raise ValueError(f'{path}: label row {index}: {error}') from error
    if len(boxes) != len(times):
        raise ValueError(f'{path}: missing label rows for decoded video')
    return boxes


def _validate_box(box, width, height):
    if not isinstance(box, list) or len(box) != 4 or any(type(value) is not int for value in box):
        raise ValueError('bbox_xyxy_inclusive must contain four integer coordinates')
    x1, y1, x2, y2 = box
    if not (0 <= x1 <= x2 < width and 0 <= y1 <= y2 < height):
        raise ValueError('bbox_xyxy_inclusive outside video bounds or reversed')


def presentation_times(video, width, height):
    probe = json.loads(subprocess.check_output([
        'ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_frames', '-show_streams',
        '-show_entries', 'frame=best_effort_timestamp,width,height:stream=time_base', '-of', 'json', str(video)
    ], text=True))
    try:
        stream, = probe['streams']
        quantum = Fraction(stream['time_base'])
        frames = probe['frames']
        stamps = [frame['best_effort_timestamp'] for frame in frames]
        if (not stamps or quantum <= 0 or any(type(stamp) is not int for stamp in stamps)
                or any(later <= earlier for earlier, later in zip(stamps, stamps[1:]))):
            raise ValueError('presentation timestamps missing or out of order')
        if any((frame['width'], frame['height']) != (width, height) for frame in frames):
            raise ValueError(f'frame dimensions must match {width}x{height}')
    except (ValueError, KeyError, ZeroDivisionError) as error:
        raise ValueError(f'{video}: invalid presentation timeline: {error}') from error
    return [stamp * quantum for stamp in stamps], quantum


def prepare_labels(config, source_video, metadata, chosen):
    from prepare_fixture import raw_frames

    width, height = metadata['width'], metadata['height']
    label_video = config.get('video', source_video)
    offset = config.get('source_start_frame', 0)
    source_times, source_quantum = presentation_times(source_video, width, height)
    if label_video == source_video:
        times, quantum = source_times, source_quantum
    else:
        times, quantum = presentation_times(label_video, width, height)
    if len(source_times) != metadata['source_frame_count'] or offset + len(times) > len(source_times):
        raise ValueError('ground_truth: labeled video span outside source video')
    relative_times = [time - times[0] for time in times]
    source_start = source_times[offset]
    tolerance = 0 if source_quantum == quantum else max(source_quantum, quantum)
    for index, time in enumerate(relative_times):
        if abs(source_times[offset + index] - source_start - time) > tolerance:
            raise ValueError(f'ground_truth: frame {index} presentation timing differs from source')
    boxes = _read_labels(config['labels'], relative_times, width, height)
    result = []
    for frame in chosen:
        source_id = frame['source_frame_id']
        label_index = source_id - offset
        if not 0 <= label_index < len(boxes):
            raise ValueError(f'ground_truth: label missing for selected source frame {source_id}')
        result.append({'schema_version': LABEL_VERSION, 'fixture_frame_id': frame['fixture_frame_id'],
                       'source_frame_id': source_id, 'label_frame_index': label_index, 'relative_us': frame['relative_us'],
                       'bbox_xyxy_inclusive': boxes[label_index]})
    excerpt_hashes = None
    if label_video != source_video:
        excerpt_hashes = [hashlib.sha256(pixels).hexdigest() for pixels in raw_frames(label_video, width, height)]
        if len(excerpt_hashes) != len(boxes):
            raise ValueError('ground_truth: labeled video decoded frame count mismatch')
    return result, excerpt_hashes, {
        'schema_version': LABEL_VERSION, 'source_start_frame': offset, 'label_frame_count': len(boxes),
        'label_sha256': common.sha256(config['labels']), 'video_sha256': common.sha256(label_video),
    }


def verify_labels(directory, fixture, frames):
    """Read frozen labels and check their identity against the prepared frame map."""
    record = fixture.get('ground_truth')
    if record is None:
        if LABEL_ROWS in fixture['files']:
            raise ValueError('ground_truth: missing fixture label identity')
        return None
    if LABEL_ROWS not in fixture['files']:
        raise ValueError(f'fixture.files.{LABEL_ROWS}: missing')
    source_hashes = {item['sha256'] for item in fixture['sources']}
    for key in ('video_sha256', 'label_sha256'):
        if not re.fullmatch(r'[0-9a-f]{64}', record[key]) or record[key] not in source_hashes:
            raise ValueError(f'ground_truth.{key}: missing source checksum')
    offset = record['source_start_frame']
    count = record['label_frame_count']
    if offset + count > fixture['source_frame_count']:
        raise ValueError('ground_truth: label span exceeds source frame count')
    rows = common.lines(directory / LABEL_ROWS)
    if len(rows) != len(frames):
        raise ValueError(f'{LABEL_ROWS}: frame count mismatch')
    for row, frame in zip(rows, frames):
        index = frame['source_frame_id'] - offset
        expected = {'schema_version': LABEL_VERSION, 'fixture_frame_id': frame['fixture_frame_id'],
                    'source_frame_id': frame['source_frame_id'], 'label_frame_index': index,
                    'relative_us': frame['relative_us']}
        if (not isinstance(row, dict) or not 0 <= index < count
                or any(type(row.get(key)) is not int or row[key] != value for key, value in expected.items())):
            raise ValueError(f'{LABEL_ROWS}: label mapping mismatch for source frame {frame["source_frame_id"]}')
        box = row['bbox_xyxy_inclusive']
        if box is not None:
            _validate_box(box, fixture['width'], fixture['height'])
    return rows
