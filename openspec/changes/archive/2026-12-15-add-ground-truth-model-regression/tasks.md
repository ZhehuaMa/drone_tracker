# Tasks

## 1. Verified label fixtures

- [x] 1.1 Accept optional labeled-video inputs in the suite configuration and freeze their verified mapping in the fixture. Update configuration, fixture preparation and verification, and the affected record schemas under `tests/tracking_regression/`. The prepared case carries exactly one checksummed label row per selected frame and uses its archived frame times and attitude.
- [x] 1.2 Exercise full-source and offset-excerpt mapping with portable fixture and configuration tests. Verify that bad timestamps, changed pixels, invalid geometry, and missing or duplicate label rows are rejected.
- [x] 1.3 Document the labeled case input in the regression README. Include an excerpt with its exact source interval, label path, video path, and first source frame.

## 2. Published-box scoring

- [x] 2.1 Produce reproducible frame scores and tracking metrics in the regression collector and metric calculation. A qualified capture-time run exports the checksummed frame scoring table and reports both overlap cutoffs, coverage, placement, center error, false tracks, acquisition and recovery, and visible miss streaks by window.
- [x] 2.2 Exercise the scoring rules with portable evidence. Cover box edges and threshold boundaries, present and absent frames, skips, suppression, delayed publication, invalid boxes, ambiguous or incomplete evidence, and acquisition intervals that end before a hit.
- [x] 2.3 Explain interpretation and evidence in the regression README. Include the sample denominators, the two overlap cutoffs, the separate publication latency, and the unlabeled-case behavior.

## 3. Effective model selection and comparison

- [x] 3.1 Support one verified effective model selection in the suite configuration, controller, identity records, and native regression runner. The exact files loaded can differ from the recording's defaults if the optional full manifest verifies. The native runner rejects missing or incompatible files before replay starts.
- [x] 3.2 Bind model comparisons to their declared checksums in the baseline and comparison paths and the affected schemas. A per-case result identifies the two model bundles, verifies all qualified rounds and other comparison conditions, and reports the scored and operational deltas.
- [x] 3.3 Exercise model manifest validation, selection, and comparison with portable tests. Cover recorded defaults and relocated copies, altered model bytes, a declared YOLO-only change, undeclared model or code changes, different labels or settings, and mixed or incomplete run sets.
- [x] 3.4 Document model selection and comparison in the regression README. Include complete manifest structure, the YAML settings for both run cohorts, one exact changed-role declaration, and the existing ordinary-comparison behavior.

## 4. Integration

- [x] 4.1 Verify the regression suite on the supported host and SDK paths. Run the portable suite checks and the supported build or SDK regression checks for the touched native entry. Record commands and exit statuses. Confirm that existing unlabeled runs and comparisons continue to validate alongside the new labeled records.

## Implementation validation

- The working tree based on `6d2863f37ef93c5fa2743176a0112234d137db60` was built on Linux `6.8.0-149-generic`, x86_64, with the RK3576 amd64 SDK image `sha256:025d0aa88983b0646a1b7a4d25cbc13dc96a6206e0148475bbfd5fad15057421`.
- `bash tests/tracking_regression/run_sdk_tests.sh --regression-only` exited 0. The ARM64 build passed the five regression CTests and the separate native memory-limit check. The Python partition covered 102 native cases and one ARM middleware case. Fixtures and model preflight tests used synthetic inputs. This included unchanged unlabeled comparisons and the new scored model comparison.
- A read-only host FFmpeg timestamp and label check exited 0 for `20261117-1535` (866 frames), `20261117-1536` (963), and `20261117-1613-01` (601).
- `git diff --check` and `openspec validate add-ground-truth-model-regression --strict` exited 0. Clang lint tools were unavailable on the host and in the SDK image.

## 5. Verification repairs

- [x] 5.1 Bind any label inputs repeated in the run configuration to the prepared fixture checksums. Cover changed labels, changed video, and a run that supplies only the fixture.
- [x] 5.2 Require project-library fingerprint evidence for both model cohorts. Cover missing fingerprints, valid empty inventories, and three declared runs with one failed round.

## Workflow follow-up

- After verification and commit, compare the old and new YOLO files on the user-selected RK3576 board using labeled clips that pass the recording checks. Use a single build with three independent qualified rounds per model and clip. Retain board, model, input, command, and run evidence and report both overlap cutoffs with the runtime results.
