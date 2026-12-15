# Six-clip evaluator follow-up — 2026-12-15

## Problem and scope

Six new native Offline runs used source revision
`3299d9428d564e46bae2826077de4abdd7c18d64`. Each runner and its initial installed
single-run evaluator exited 0. Raw integrity checks found no damaged or missing
records. The capture-time scores for `20261117-1613-01` were nevertheless
unavailable because the evaluator classified one documented nonpublication as
missing evidence.

A nonpublication means that the production pipeline deliberately made no output
call for that frame. This differs from losing the evidence of an output call.
The correction changes Python evidence interpretation and scoring only. The
runner, models, tracking algorithm, native recordings, and original evaluations
remain unchanged. Task 8.2 in [Tasks](./tasks.md) was reopened during repair and
returned to complete after the checks below.

## Exact recorded evidence

The affected source frame has index 596 and stable frame ID 597. Its source time
is 9,930,155,555 ns. Run ID `37096915479527`, round 1, update 575 retains:

- `UpdateEnd` at monotonic time `6451430118594`, reason `NanoJump`, with the
  `Consumed` flag absent.
- `PublishSkipped` at `6451430121005`, reason `NotConsumed`, with the same source,
  run, round, and update identities.
- `RoundEnd` later at `6451712340924`.

This is not an EOF truncation. Production `src/drone_tracker_node.cpp:1522`
emits this skip when the update reports `consumed=false`. The evaluator had
recognized `ObservationSuppressed` but had not recognized this distinct
`PublishSkipped` case.

## Correction and requirement mapping

`tools/offline/events.py` now joins this skip to its completed update by exact
run, round, update, and source-frame identity. It requires the selected frame's
round to agree, the update's `Consumed` flag to be absent, and completion to
precede the skip. `tools/offline/scoring.py` preserves the outcome as
`selected_not_consumed`. It remains separate from consumer skipping and repeated
observation suppression. No output, geometry, validity, or prediction is created.
A visible frame with this known outcome remains a miss.

The affected contracts are already required by the [Evaluation
specification](./specs/rk3576-offline-evaluation/spec.md): exact identity joins,
complete capture-time inventory, known skips distinct from missing evidence,
explicit denominators, and preservation of earlier evidence. The [Runner
specification](./specs/rk3576-offline-runner/spec.md) requires observable frame
selection and known absent output. The [Design](./design.md), decisions 7, 8, and
10, describes those identities and scoring populations. The [Proposal](./proposal.md)
keeps evaluation independent of model execution. No planning semantics or schema
versions need to change for this correction. The evaluation guide now explains
the outcome and the evidence needed to establish it.

## Validation

The full focused evaluator suite passes **22/22**, exit 0:

```bash
/home/mzh/miniconda3/bin/python -B -m unittest discover -s tools/offline/tests -v
```

The added deterministic case uses the actual run, frame, update, and event times.
It checks both visible and absent labels without inventing a box. Negative cases
cover an absent completion, a consumed update, wrong update/frame/round/run,
a skip preceding completion, and an unrelated skip reason. Consumer skipping
retains its separate outcome.

All six immutable runs were evaluated again on the host in new destinations.
Every evaluator exited 0 and every integrity report remained complete with zero
issues. Hashing every run file before and after each evaluation confirmed no
mutation. The original evaluations remain in `evaluations/`; corrected reports
are in `evaluations-fixed/` within the retained six-clip evidence directory.

All operational metric content is identical before and after the correction.
The entire metric content of the other five clips is also identical. For
`1613-01`, the previously observed numbers become authoritative after recognizing
the known skip: visible coverage is 405/468, success at IoU 0.50 is 379/468, and
success at IoU 0.75 is 61/468. IoU is box intersection area divided by union area.
The earlier unavailable report is preserved; no native retry replaced it.

`openspec instructions apply --change add-rk3576-offline-mode --json` reports
54/54 and `all_done`. Strict OpenSpec validation and changed-file whitespace
checks exit 0. The regression suite and all C++ sources remain unchanged.

## Evidence and limits

The retained directory is
`/home/mzh/nickluo/offline-six-clips-20261215/`. It contains the test log,
`reevaluation-commands.json`, exact evaluator source copies, new and original
reports, `evaluator-fix-consistency.json`, raw runs, configurations, source/model
identities, build provenance, and board inventories. Its final report records the
follow-up evaluator commit separately from the native runner revision.

This is a targeted follow-up verification, not another iteration of the earlier
three-step independent loop. No new critical or warning issue was found in the
affected paths. The existing compressed-code readability suggestion remains.
Physical camera/HDMI, flight, production-board deployment, and Jetson execution
remain outside this development-board workload. No new native execution was
needed for a Python reader correction against the already-retained evidence.
