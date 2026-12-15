# Verify-fix summary

## Run: 2026-12-15

- Change: `add-rk3576-offline-mode`.
- Status: **complete**.
- Base revision: `a5c3e4581b9add7537ee49be0ff4ae39ddbcc698`, with the uncommitted Offline implementation.
- Planning input: [Proposal](./proposal.md), [Design](./design.md), [Tasks](./tasks.md), [Runner specification](./specs/rk3576-offline-runner/spec.md), and [Evaluation specification](./specs/rk3576-offline-evaluation/spec.md).
- Existing implementation evidence: [Implementation validation](./implementation-validation.md).
- Preflight: both required global verification/application skills exist. OpenSpec resolves the existing repository-local change and reports 54/54 tasks complete.
- Verify-fix steps completed: 3.
- Latest verification counts: CRITICAL **0**, WARNING **0**, SUGGESTION **1** from the fresh Step 3 verification.
- Final outcome: fresh Step 3 verification confirms **zero CRITICAL and zero WARNING issues**. Nine warnings from earlier steps were repaired and independently verified. One nonblocking readability suggestion remains.

### Step 1

- Status: verification and repairs complete; awaiting independent verification of fixes.
- Initial verification counts: CRITICAL **0**, WARNING **4**, SUGGESTION **1**.
- Fix status: Apply is repairing the four warnings; fresh independent verification is required after the fixes.
- WARNING 1: acquisition and visible-miss intervals extend through inactive periods into later rounds. Analysis subwindows also reset the true onset and lose truncation state.
- WARNING 2: evidence integrity does not compare captured publication success and completion time with the matching raw diagnostic events. Altered saved publication records can contradict authoritative events without an issue.
- WARNING 3: capture-time scoring combines selected-but-suppressed results with consumer-skipped frames and does not give misplaced geometry a distinct status.
- WARNING 4: predicted-observation center error exists per row but is absent from the aggregate metrics and report.
- SUGGESTION 1: compressed multi-action code reduces maintainability. This does not block the loop.
- Files changed and post-fix checks: pending reviewer report. No blocker has been reported.
- Fix progress: WARNING 2 repaired in the evaluator. Exact forward and reverse publication joins now validate outcomes, identities, duration/boundaries, and selected source-frame linkage. Timed replay requires one consistent attempt per source frame. Host evaluator tests pass 17/17; both retained native runs still report zero integrity issues (18,052 diagnostic events / 2,115 outputs and 8,679 events / 1,023 outputs). Remaining warnings are still under repair.
- Initial full report: [Step 1 verification](./verification-step-1.md).
- Fix progress: WARNING 1 and WARNING 3 repaired in scoring. Visibility intervals stop at OFF and new-round boundaries before analysis-window clipping; acquisition/reacquisition retains the original onset and truncation flags. Capture-time rows distinguish suppressed, skipped, misplaced, invalid, failed, and missing evidence. Host tests pass 19/19. WARNING 4 remains under repair; runner/C++ sources are unchanged by these fixes.
- Final fix outcome: all four warnings repaired. Predicted-observation center error now has an aggregate pixel-valued distribution with its count, population, window, and availability, also shown in the English report. Changes are in `tools/offline/integrity.py`, `tools/offline/events.py`, `tools/offline/scoring.py`, `tools/offline/report.py`, `tools/offline/tests/test_evaluator.py`, and `docs/testing/offline-evaluation.md`. Tasks 6.2, 8.2, 8.4, and 9.1 were reopened during repair and returned to complete after validation.
- Final checks: 19/19 host evaluator tests pass; strict OpenSpec validation and whitespace checks exit 0; Apply reports 54/54 `all_done`; regression files are unchanged. Re-evaluating both unchanged retained native runs exits 0 with zero integrity issues. The real prediction run has 163 center-error samples, mean 3.997358427883835 pixels; its capture accuracy remains unavailable as required.
- Evidence: new `verify-step-1-host-tests.log` and `verify-step-1-evaluation-*` directories under the retained validation root. No blocker. Runner/C++ binaries are unchanged; installed evaluator copies require a supported build/install refresh before the six-clip job.

### Step 2

- Status: independent verification and repairs complete; awaiting fresh verification of the fixes.
- Initial verification counts: CRITICAL **0**, WARNING **5**, SUGGESTION **1**.
- Scope: verify the repaired implementation against all artifacts and the Step 1 counterexamples, without treating its applied fixes as a clean verification result.
- Progress: Step 1 scoring-boundary and prediction center-error repairs are confirmed in review. The fresh reviewer is reproducing potential catch-up call-start window selection and operational recovery round-boundary defects. These are provisional observations; final counts are not yet available. Source evaluator is used; the supported install/deployment refresh is reserved for job 5 after the code commit.
- Reproduced observations before Apply: a catch-up call starting at 90 ms and ending at 110 ms is omitted from `[0,100 ms)`; an unrecovered interval starts at 0.5 s in a round ending at 1 s but extends to a 4 s clip end. Source inspection also found node-specific remappings lost by the adapter node and preparation cancellation not linked to ROS shutdown. A checked timestamp-rebasing collision counterexample is under review. Final severity/counts are pending the full report.
- Initial full report: [Step 2 verification](./verification-step-2.md). Final initial counts are 0 CRITICAL, 5 WARNING, 1 SUGGESTION. The fifth warning confirms unchecked microsecond collisions after timestamp rebasing. The existing 19/19 tests pass but miss these cases. Tasks 2.4, 3.3, 5.4, 7.2, and 7.4 are reopened during repair (Apply 49/54 ready); no lifecycle actions were returned. Arithmetic, ROS-name resolution, cancellation, and operational interval fixes are in progress.
- WARNING 1 repair evidence: production `CatchupEnd` events have a zero phase-duration field, so reading that field also produced false zero timings. The repair derives complete catch-up phase duration from exact `InitializeEnd` to `CatchupEnd` joins and selects windows by the derived start, while retaining step-call start boundaries. This follows the established formula without changing tracking semantics or event formats.
- Fix progress: all five targeted fixes are written. C++ now uses names resolved by the production node without remap chaining, links shutdown cancellation through FFmpeg/bag preparation, retains interrupted timeout statuses, and checks rebased microsecond frame identities before clock release. Python now uses exact initialization/catch-up joins with step conservation and ends unrecovered bounds at `RoundEnd`. Focused tests are added; 21-test host suite and the supported Offline SDK subset are starting. Post-fix counts remain unverified.
- Check progress: host evaluator tests pass 21/21. Both unchanged retained native runs re-evaluate with exit 0 and zero integrity issues; repaired catch-up phase durations are 216.215 ms and 639.139 ms instead of false zero values. The SDK subset is building, including production-node remap/chaining and clock-collision tests. Preparation shutdown/130 will be checked with an isolated candidate; the original board installation is preserved for the later committed-source rebuild.
- SDK result: supported Offline build/tests pass 4/4, exit 0, including node-specific remappings/chaining, timestamp collision, and cancellation fixtures. `clang-tidy` and `clangd` are unavailable. Board identity/deployment/permissions/topology and independent Runtime 2.3.2 baseline checksum were rechecked; native candidate checks are pending.
- Candidate identity: `drone_tracker_node` SHA-256 `9050956935aa0b345180ae95acbd6e65578d1b74a0561de6a0835641363ef81c`, retained under `verify-step-2-candidate/bin/` in the existing validation root and an isolated matching board directory. Native mapped transport, cache-preparation SIGINT, and mapped-input real-model EOF checks are running.
- Native progress: mapped production ROS transport passes with exit 0. SIGINT during cache preparation returns 130 after 0.216 s, with 209,793,024 resident bytes observed in `preparing`, zero timed frames, and an explicit incomplete cancellation record. Real-model mapped EOF remains active.
- Final outcome: all five warnings repaired. Changed implementation/test areas are `src/offline/clock.h`, `src/offline/message_source.cpp`, `src/offline/message_source.h`, `src/offline/ros_adapters.cpp`, `src/offline/ros_adapters.h`, `src/offline/playback.cpp`, `src/offline/runner.cpp`, `src/offline/tests/core_test.cpp`, `src/offline/tests/input_transport_test.cpp`, `tools/offline/metrics.py`, `tools/offline/integrity.py`, `tools/offline/tests/test_evaluator.py`, and the Offline ownership/operations/evaluation guides.
- Final checks: host 21/21, supported SDK 4/4, native mapped transport exit 0, preparation SIGINT exit 130 with zero supply, mapped real-model EOF exit 0, and closed-run evaluator exit 0 with zero issues (18,008 events / 2,119 outputs). Apply reports 54/54 `all_done`; strict OpenSpec and whitespace checks exit 0; regression files are unchanged. No blocker.
- Retained source snapshot SHA-256: `82b2284364a9df6b6ddc03315536600e6dd6c0f8d27be1ccae3d4f5bddfa28a0`. Raw commands/statuses/configurations are in `verify-step-2-*` under the existing validation root. The original board installation was preserved. Fresh verification is still required; these successful repairs do not imply zero findings.

### Step 3

- Status: independent verification complete; no implementation fixes needed.
- Verification counts: CRITICAL **0**, WARNING **0**, SUGGESTION **1**.
- Scope: verify the full implementation and Step 2 fixes against all planning artifacts and retained evidence.
- Progress: the reviewer read all artifacts and traced runner configuration, cache, recorded messages, source ownership, publication observer, output recorder, integrity reader, and scoring. Step 1 and Step 2 fixes appear integrated. Operational statistics and schema/completion failure handling are being checked; no final counts or edits yet.
- Check progress: host evaluator 21/21 passes; strict OpenSpec and whitespace checks exit 0; regression diff is empty. Component checks and actual Step 2 native commands/results were reviewed. No new actionable issue is confirmed so far; saved-run reevaluation and full requirement/scenario mapping are still in progress.
- Final check evidence: fresh evaluations of mapped candidate and prediction-slow runs both exit 0 with zero integrity issues (18,008 events / 2,119 outputs and 8,679 events / 1,023 outputs). All 56 retained implementation source hashes match Step 2; candidate executable SHA-256 `9050956935aa0b345180ae95acbd6e65578d1b74a0561de6a0835641363ef81c` is rechecked. No source repair is needed in this step.
- Coverage: all 54 tasks, 43 requirements, and 49 scenarios reviewed. Host evaluator tests pass 21/21; strict validation and whitespace checks exit 0; regression files are unchanged.
- Full report: [Step 3 verification](./verification-step-3.md). Retained machine-readable result: `verify-step-3-checks.json` in the existing validation root.

## Remaining suggestion and delivery limits

- **SUGGESTION 1:** some new modules combine multiple actions on long lines. A later focused readability pass could split those into named helpers. This is nonblocking; no broad style rewrite was performed.
- No unresolved critical or warning findings or blockers remain. No commit, specification synchronization, or archive was performed by this verify-fix job.
- Job 5 must refresh the supported build/install and deployment from the committed source. Existing original board/evaluator installations predate these repairs; isolated Step 2 candidate evidence remains retained.
- Validation used the development Firefly RK3576 board and off-board evaluator. No production-board, camera/HDMI, flight, or Jetson hardware acceptance is claimed. `clang-tidy` and `clangd` were unavailable; supported compiler and focused checks passed. Step 3 reused and checked saved evidence rather than performing a new board execution.
- Initial check evidence: existing host evaluator checks pass 15/15; strict OpenSpec validation and whitespace checks exit 0; regression-suite files are unchanged. The reviewer reproduced all four warnings before starting Apply.

## Six-clip follow-up: 2026-12-15

The later six-clip execution exposed an evaluator gap outside the earlier loop's
fixtures. A selected frame in `1613-01` had an exact `UpdateEnd` followed by
`PublishSkipped(NotConsumed)`, but scoring called it missing evidence. Task 8.2
was reopened and repaired without changing runner or algorithm behavior.

The [targeted validation report](./six-clip-evaluator-fix-validation.md) records
the source identities, exact event join, requirement mapping, 22/22 passing
evaluator tests, and six new successful evaluations of the unchanged run files.
All six retain zero raw integrity issues. Five metric reports are unchanged; the
sixth now makes its existing observed capture-time numbers authoritative because
the nonpublication is known. Initial evaluations are preserved.

Follow-up status: complete; Apply is 54/54 `all_done`. Targeted review found no new
critical or warning issue. The earlier independent loop remains three steps;
this focused follow-up does not replace its historical verification reports.
Its one readability suggestion remains open.
