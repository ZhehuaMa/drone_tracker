# Offline execution components

[Operations guide](../../docs/operations/RK3576_OFFLINE.md) · [Evaluation guide](../../docs/testing/offline-evaluation.md)

`drone_tracker_node` selects `execution.mode` before opening a camera or display.
Offline uses the production `DroneTrackerNode`, tracking algorithm, model loaders,
frame builder, and ROS subscribers. It replaces input and evidence ownership only.
The installed evaluator reads saved evidence without loading ROS or models.
Input, trigger, and conflict-check topic names resolve through the production node
once, including remaps targeted at `drone_tracker_node`. The separate publisher
node uses those resolved names without applying a second remap. ROS shutdown sets
a weakly owned cancellation flag for video and message preparation; no callback
retains a reference to a destroyed run. The armed controller validates every
rebased frame timestamp before playback can quantize it to microseconds.

| Component | Owner and permitted access | Release condition |
|---|---|---|
| `config.*`, `video_cache.*`, `message_source.*` | Controller prepares all immutable pixels and typed messages | Readers and decoder workers close before playback; shared pixels survive outstanding frames |
| `clock.h`, `playback.*` | One supplier produces references and typed input publications | Wakeable cancellation, then controller joins the supplier |
| `frame_source.*` | Supplier produces; one production consumer drains; control callbacks change the round gate | OFF closes admission and accounts for queued frames; no clip rewind |
| Production tracking and detector | Own model/device resources and retained frame references | Production shutdown joins workers before releasing their dependencies |
| `ros_adapters.*` | Supplier publishes; controller spins the production ROS executor | Stop supplier before destroying subscribers and publishers |
| `observer.h`, `output_recorder.*` | Publication callers offer immutable serialized payloads; one writer owns the output bag | Stop callbacks, seal admission, drain in-flight/queued payloads, close, read back counts, join |
| `diagnostics.*` | One owned child process writes this execution's raw events | End event producers, synchronize, stop only the owned child; owner PID monitoring ends the child after forced parent death |
| `runner.cpp` | Controller owns preparation, readiness, release, finalization, and finite budgets | Complete evidence only after all producer and writer accesses end |

Run records use version 1. JSON schemas in `schema/` describe the shared contract.
`frames.jsonl` preserves source identities and nanosecond presentation offsets.
`replay.jsonl` describes attempted supply on the monotonic clock. A monotonic clock
measures elapsed time without calendar corrections. `frame-dispositions.json`
retains source-gate outcomes; raw diagnostics distinguish selected and skipped
dequeued frames. `publications.jsonl` links actual call results to output bag items.
`configuration.resolved.json` stores each effective parameter's type and value.
`completion.json` includes closed-file hashes, actual statuses, counts, and reason.
`ending.json` preserves the original termination reason before cleanup begins,
including when a later cleanup timeout prevents normal finalization.

For example, `reason: eof` with `complete: true` means the verified clip ended and
all required evidence closed successfully. `reason: interrupted` retains an
incomplete execution with exit 130. A missing completion record is incomplete.
Timeout termination never frees possibly active device memory underneath a worker.
