# Verification step 1 — 2026-12-15

This is the initial independent verification of `add-rk3576-offline-mode` before fixes in this step. The reviewed base is `a5c3e4581b9add7537ee49be0ff4ae39ddbcc698` plus the uncommitted implementation. The review reads [Proposal](./proposal.md), [Design](./design.md), [Tasks](./tasks.md), [Runner requirements](./specs/rk3576-offline-runner/spec.md), [Evaluator requirements](./specs/rk3576-offline-evaluation/spec.md), and [implementation evidence](./implementation-validation.md).

## Initial scorecard

| Dimension | Result |
|---|---|
| Completeness | 54/54 tracked tasks checked; all new requirement areas have implementation. Four correctness gaps remain below. |
| Correctness | Runner paths and evaluator requirement mappings reviewed; four evaluator divergences need correction. Existing tests pass but do not cover these counterexamples. |
| Coherence | Shared production pipeline, typed ROS transport, immutable cache, independent supply, optional output hooks, and standalone evaluator follow the design. One maintainability suggestion remains. |

Initial findings: **0 CRITICAL, 4 WARNING, 1 SUGGESTION**. No planning artifact or applicable review dimension was skipped. Native results cited here are the retained development-board results; this review does not claim new production-board, camera, HDMI, flight, or Jetson hardware acceptance.

## Requirement and scenario mapping

All runner requirements and their scenarios map to these implementation and evidence groups:

| Requirements | Implementation and scenario evidence |
|---|---|
| Normal parameter format; shared model replacement; existing tools remain independent | `src/drone_tracker_main.cpp`, `src/offline/config.cpp`, `src/offline/runner.cpp`; strict configuration tests, retained real-model runs, unchanged regression sources and existing passing SDK checks |
| Entire-video preparation; failure prevents playback; explicit alignment; timestamp rebasing; typed timestamp rules | `src/offline/video_cache.cpp`, `src/offline/clock.h`, `src/offline/message_source.cpp`; focused luminance/time/allocation/mutation/message tests and model-failure run before supply |
| ROS auxiliary delivery; readiness/topic control; independent schedule | `src/offline/ros_adapters.cpp`, `src/offline/playback.cpp`, `src/offline/runner.cpp`; native ROS callback/control/conflict test and blocked-consumer test |
| Observable frame selection; cached lifetime; recorded round controls | `src/offline/frame_source.cpp`, production consumer, raw frame events; queue/full/latest/retained-view tests and two-round transport checks |
| Default owned diagnostics; independent publication endpoints; all output retention; visible capture failure | `src/offline/diagnostics.cpp`, `src/offline/observer.h`, `src/offline/output_recorder.cpp`, `src/drone_tracker_node.cpp`; worker/protocol/output fault tests and current-run native evidence |
| Self-contained run; finalization/failure ownership | `src/offline/runner.cpp`, schemas and component ownership guide; native EOF, cancellation, model failure, diagnostic failure, forced-kill and detector-spanning-EOF evidence |

All evaluator requirements and scenarios map to these groups:

| Requirements | Implementation and scenario evidence |
|---|---|
| Exactly one run; execution independence; immutable reports | `tools/offline/evaluate.py`, `records.py`, `report.py`; CLI rejection, relocated input, protected destination, read-only/deterministic-report tests |
| Evidence validation; exact identity joins | `tools/offline/integrity.py`, `events.py`; version/hash/CRC/pair/sequence tests and retained native-run readback. Warning 2 identifies a missing publication-outcome cross-check. |
| Distinct times; source/supply latency | `tools/offline/metrics.py`; deterministic 80/70/60 ms and failed-call tests |
| Continuity; control separation; processing/request/recovery/input metrics; windows | `tools/offline/metrics.py`; empty/no-event, 388 ms boundary, replacement, 24/22/2 catch-up and frame-accounting tests |
| Optional labels; floating geometry; capture inventory/denominators; acquisition/miss intervals | `labels.py`, `scoring.py`; label/one-pixel/100-80-60/skip tests. Warnings 1 and 3 identify missing round/window and miss-category scenarios. |
| Prediction reference time; changing-size interpolation; support boundaries; coverage; no synthetic outputs | `interpolation.py`, `scoring.py`; exact/interpolated/visibility/cut/range tests and 164 real predicted observations. Warning 4 identifies missing aggregate prediction center-error reporting. |
| Uncertainty and original evidence | Metric availability descriptors and new-directory report tests; incomplete startup/cancellation/kill evidence remains explicit |

## Warnings and reproductions

1. **Round and window boundaries corrupt acquisition/miss intervals.** `tools/offline/scoring.py:101` rebuilds visible segments from the already window-filtered active rows and ends every round's last segment at the entire window end. A four-second fixture with round 1 active only in [0,1), OFF in [1,2), and round 2 in [2,4) reports round 1's unacquired lower bound as 4,000 ms instead of 1,000 ms. It also resets acquisition kind/onset at each window and can miss left truncation when the boundary falls between frames. Build full source-time segments first, stop at inactive/round boundaries, then intersect each window while retaining original onset and hit status.
2. **Saved publication results are not reconciled with raw call evidence.** `tools/offline/integrity.py:156` checks observation payloads, but does not compare the attempt's success, timestamps, update/request/capture identities with its raw publication start/end. It also does not require reverse one-to-one coverage of raw attempts. Flipping `success` and adding 1 ms to `end_ns` in an otherwise intact native-run object still yields `complete: true`. Add exact forward/reverse joins and frame/replay conservation checks so contradictory evidence cannot produce authoritative metrics.
3. **Capture rows omit required outcome distinctions.** `tools/offline/scoring.py:54` calls every complete missing publication a `known_miss`, including a selected update whose observation was deliberately suppressed. Misplaced finite boxes retain `valid_output` without an explicit placement classification. Preserve suppression events by exact source identity and emit separate skip/rejection/residual/suppressed/invalid/misplaced outcomes. Keep known misses in the accuracy denominator.
4. **Prediction center-error metrics are missing.** `tools/offline/scoring.py:155` calculates row-level center error but omits its aggregate distribution and report. Add a pixels-valued descriptor over valid predicted boxes with scorable visible labels, including count, window, availability, and population. Show it in the English report beside prediction coverage.

## Suggestion

1. Some new modules combine multiple statements and decisions on long lines, for example `src/offline/runner.cpp:350` and `tools/offline/metrics.py:159`. A later focused readability pass could split these into named helpers. This is a maintainability suggestion, not a correctness blocker or a request to broaden this change.

## Checks run before fixes

- `/home/mzh/miniconda3/bin/python -B -m unittest discover -s tools/offline/tests -v`: 15/15 passed, exit 0.
- `openspec validate add-rk3576-offline-mode --strict`: exit 0.
- `git diff --check`: exit 0.
- `git diff -- tests/tracking_regression`: empty, exit 0.
- Direct round-boundary and contradictory-publication reproductions: both demonstrate the warnings above; script exit 0.

No CRITICAL issues were found. Four WARNING issues require fixes and a fresh independent verification. One SUGGESTION remains.

## Fix outcome

All four warnings were repaired through `openspec-apply-change` for this same change. Tasks 6.2, 8.2, 8.4, and 9.1 were reopened while their fixes were implemented and restored only after targeted checks. Refreshed Apply reports **54/54**, `all_done`. No lifecycle actions were returned.

- Warning 1: `tools/offline/scoring.py` builds full source-time visibility segments, ends them at inactive/new-round boundaries, and applies named windows afterward. Acquisition kind, original onset, lower bounds, and clipped miss intervals remain explicit.
- Warning 2: `tools/offline/integrity.py` reconciles each captured bbox/LOS attempt with exactly one raw observation and call start/end. It checks success/validity, run/round/update/request/frame identities, measured duration, and the diagnostic timestamp bounds around the actual call. It also checks reverse attempt coverage, selected-frame linkage, and exact timed-frame supply/admission/clock conservation. Raw diagnostic event timestamps surround the actual call, so they are bounds rather than invented equal publication endpoints.
- Warning 3: `tools/offline/events.py` retains exact suppression evidence on its source frame. `tools/offline/scoring.py` emits separate suppressed, consumer-skipped, rejected, residual, failed-call, invalid, misplaced, false-track, and missing-evidence statuses. Missing selected-frame observation evidence makes capture accuracy unavailable; known losses remain in the denominator.
- Warning 4: `tools/offline/scoring.py` emits `predicted_observations.center_error_px` in pixels over valid predicted boxes with scorable visible labels. `tools/offline/report.py` includes its distribution, count, availability, and population. `docs/testing/offline-evaluation.md` explains these contracts.
- Targeted regression tests were added in `tools/offline/tests/test_evaluator.py` for the demonstrated round/window boundaries, outcome/identity contradictions, reverse publication linkage, frame-supply conservation, capture categories, and prediction center-error report.

Final targeted checks:

| Command/check | Result |
|---|---|
| `/home/mzh/miniconda3/bin/python -B -m unittest discover -s tools/offline/tests -v` | 19/19 passed, exit 0; retained `verify-step-1-host-tests.log` |
| Source evaluator on untouched `run-final-smoke` with retained `analysis-basic.json`, output `verify-step-1-evaluation-final-smoke` | Exit 0; 18,052 diagnostic events, 2,115 outputs, zero integrity issues; capture metrics available |
| Source evaluator on untouched `run-prediction-slow`, output `verify-step-1-evaluation-prediction-slow` | Exit 0; 8,679 events, 1,023 outputs, zero integrity issues; predicted center error has 163 samples, mean 3.997358427883835 pixels; capture accuracy remains unavailable |
| Refreshed Apply and strict OpenSpec validation | 54/54 `all_done`, validation exit 0 |
| `git diff --check`; regression-source diff | Exit 0; regression files unchanged |

New reports/logs are under the previously retained `/home/mzh/nickluo/offline-validation-20261215/` directory. Existing run/evaluation directories were not overwritten.

Only evaluator Python, its focused tests, its guide, and this verification report changed in this step. No C++ or runner binary changed, so no new hardware run or C++ rebuild was required for these evaluator-only repairs. Existing installed evaluator copies predate the repairs. Refresh them with the supported build/install command before using the installed entry for the six-clip job:

```bash
./build.sh --artifacts-dir /home/mzh/nickluo/offline-build-20261215 --jobs 6
```

The source entry `tools/offline/evaluate.py` already uses the repaired modules. The initial verification counts remain **0 CRITICAL, 4 WARNING, 1 SUGGESTION**; applied fixes do not establish new zero verification counts. A fresh independent verify-fix step must verify the repairs. The readability suggestion remains. No blocker was encountered; no commit or archive was made.
