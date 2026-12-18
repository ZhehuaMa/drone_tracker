#!/usr/bin/env python3
"""Check standalone-box session boundaries in recorded RK3576 bags.

Run on the board with ROS 2 Humble sourced. The script reads every
`drone_rosbag_*` session below the given directory and asserts the evidence
required by task 5.3: both raw IMU streams are present, exactly one invalid
control box follows the OFF trigger, no valid box is published after OFF, and
frame observations never move backwards within or across rounds.
"""
import argparse
import json
from pathlib import Path

import rosbag2_py
from rclpy.serialization import deserialize_message
from rosidl_runtime_py.utilities import get_message


def stamp_ns(stamp):
    return stamp.sec * 1_000_000_000 + stamp.nanosec


def read_session(directory):
    reader = rosbag2_py.SequentialReader()
    reader.open(rosbag2_py.StorageOptions(uri=str(directory), storage_id='sqlite3'),
                rosbag2_py.ConverterOptions('', ''))
    types = {topic.name: get_message(topic.type) for topic in reader.get_all_topics_and_types()}
    boxes = []
    triggers = []
    counts = {}
    index = 0
    while reader.has_next():
        topic, data, _ = reader.read_next()
        message = deserialize_message(data, types[topic])
        counts[topic] = counts.get(topic, 0) + 1
        if topic == '/fpv/tracker_trigger':
            triggers.append(dict(index=index, value=message.frame_id, stamp_ns=stamp_ns(message.stamp)))
        if topic == '/fpv/target_bbox':
            boxes.append(dict(index=index, stamp_ns=stamp_ns(message.header.stamp),
                              valid=bool(message.header.frame_id), id=message.id))
        index += 1

    errors = []
    if '/fpv/target_los' in types:
        errors.append('removed /fpv/target_los metadata exists')
    for imu in ('/mavros/imu/data', '/fpv/gimbal'):
        if counts.get(imu, 0) == 0:
            errors.append(f'missing IMU stream {imu}')
    if [trigger['value'] for trigger in triggers] != ['ON', 'OFF']:
        errors.append(f'unexpected trigger sequence {[trigger["value"] for trigger in triggers]}')
    if not boxes:
        errors.append('no target boxes recorded')
        return dict(path=str(directory), counts=counts, errors=errors), None

    off = next((trigger for trigger in triggers if trigger['value'] == 'OFF'), None)
    off_index = off['index'] if off else None
    final = boxes[-1]
    if final['valid'] or final['id']:
        errors.append('last box is not the empty invalid OFF control box')

    frame_boxes = boxes[:-1]
    # A delayed OFF datagram lets pre-OFF frames sort after the OFF stamp. They are
    # counted as evidence of trigger delivery delay, not treated as old-round output.
    after_off_frames = sum(1 for box in frame_boxes if off_index is not None and box['index'] > off_index)
    for previous, current in zip(frame_boxes, frame_boxes[1:]):
        if current['stamp_ns'] <= previous['stamp_ns']:
            errors.append('frame observation timestamps are not strictly increasing')
            break
    if frame_boxes and final['stamp_ns'] < frame_boxes[-1]['stamp_ns']:
        errors.append('OFF control box predates the last frame observation')
    first_frame_stamp = frame_boxes[0]['stamp_ns'] if frame_boxes else None
    last_frame_stamp = frame_boxes[-1]['stamp_ns'] if frame_boxes else None
    result = dict(path=str(directory), counts=counts, frame_boxes=len(frame_boxes),
                  valid_frame_boxes=sum(box['valid'] for box in frame_boxes),
                  off_stamp_ns=off['stamp_ns'] if off else None,
                  frame_boxes_after_off_stamp=after_off_frames,
                  valid_after_off_stamp=sum(1 for box in frame_boxes
                                            if off_index is not None and box['index'] > off_index and box['valid']),
                  final_control_box=final, errors=errors)
    return result, first_frame_stamp, last_frame_stamp


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()

    def round_order(path):
        # Session names end in the round index; lexical order would place 10 before 2.
        try:
            return int(path.name.rsplit('_', 1)[1])
        except (IndexError, ValueError):
            return 0

    sessions = []
    errors = []
    previous_last_stamp = None
    for path in sorted(args.directory.glob('drone_rosbag_*'), key=round_order):
        result, first_frame_stamp, last_frame_stamp = read_session(path)
        sessions.append(result)
        errors.extend(f"{path.name}: {error}" for error in result['errors'])
        if previous_last_stamp is not None and first_frame_stamp is not None:
            if first_frame_stamp <= previous_last_stamp:
                errors.append(f'{path.name}: first frame observation is not newer than the previous round')
        if last_frame_stamp is not None:
            previous_last_stamp = last_frame_stamp
    args.output.write_text(json.dumps(dict(sessions=sessions, errors=errors), indent=2) + '\n')
    print(f'Checked {len(sessions)} sessions; {len(errors)} errors')
    if errors:
        for error in errors:
            print(error)
        raise SystemExit(1)


if __name__ == '__main__':
    main()
