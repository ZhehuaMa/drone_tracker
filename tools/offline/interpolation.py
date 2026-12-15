"""Ground-truth interpolation version 1: all four continuous edges, no extrapolation."""
from bisect import bisect_left

POLICY_VERSION = 1


def interpolate(labels, reference_ns):
    result = dict(policy_version=POLICY_VERSION, reference_ns=reference_ns, classification="unscorable",
                  reason=None, box=None, weight=None, bounding_frame_ids=[], bounding_times_ns=[])
    times = [row["time_ns"] for row in labels]
    index = bisect_left(times, reference_ns)
    if index < len(labels) and times[index] == reference_ns:
        label = labels[index]
        result.update(classification="exact" if label["box"] is not None else "exact_absent",
                      box=label["box"], weight=0, bounding_frame_ids=[label["frame_id"]],
                      bounding_times_ns=[reference_ns])
        return result
    if index == 0 or index == len(labels):
        result["reason"] = "outside_label_range"
        return result
    left, right = labels[index - 1], labels[index]
    result.update(bounding_frame_ids=[left["frame_id"], right["frame_id"]],
                  bounding_times_ns=[left["time_ns"], right["time_ns"]],
                  interval_ns=right["time_ns"] - left["time_ns"])
    if right["frame_index"] != left["frame_index"] + 1:
        result["reason"] = "missing_adjacent_label"
    elif left["target"] != right["target"]:
        result["reason"] = "identity_change"
    elif (left["width"], left["height"]) != (right["width"], right["height"]):
        result["reason"] = "dimension_change"
    elif right.get("known_cut"):
        result["reason"] = "known_cut"
    elif (left["box"] is None) != (right["box"] is None):
        result["reason"] = "visibility_transition_unresolved"
    else:
        weight = (reference_ns - left["time_ns"]) / (right["time_ns"] - left["time_ns"])
        result["weight"] = weight
        if left["box"] is None:
            result["classification"] = "interpolated_absent"
        else:
            result.update(classification="interpolated", box=[(1 - weight) * a + weight * b
                          for a, b in zip(left["box"], right["box"])])
    return result
