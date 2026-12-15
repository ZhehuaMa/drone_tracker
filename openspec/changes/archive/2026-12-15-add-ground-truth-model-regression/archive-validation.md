# Archive validation — 2026-12-15

The change was synchronized and archived from source revision
`d14e56d897008efb66a1daa7fb9bc67751bcc32e` on branch `rk3576`.
The implementation and its earlier verification are committed in `81570f2`.
This archival operation changes specifications and planning records only.

## Readiness and synchronization

- All four planning artifacts are complete. The CLI reports 13 of 13 tasks
  complete. The existing [verification summary](./verify-fix-summary.md) records
  zero CRITICAL, WARNING, and SUGGESTION findings after two verification steps.
- The proposal, design, tasks, delta requirements, existing verification evidence,
  and intervening regression changes were reviewed before synchronization.
- `openspec/specs/rk3576-tracking-regression/spec.md` received nine added and two
  modified requirements. All 11 delta requirements match after synchronization.
  The established Purpose and 37 unrelated requirement blocks were preserved.
- The archive destination is
  `openspec/changes/archive/2026-12-15-add-ground-truth-model-regression/`.
  It was checked for collisions before synchronization and before the move.

## Fresh checks

The actual platform was Linux x86_64, kernel `6.8.0-149-generic`.
Portable tests used the installed amd64 SDK image
`sha256:025d0aa88983b0646a1b7a4d25cbc13dc96a6206e0148475bbfd5fad15057421`,
with a read-only source mount and Docker networking disabled. Inputs and model
identities in these tests were synthetic; no recorded clip or real model was
used for this archival operation.

| Check | Exit status | Result |
| --- | --- | --- |
| `openspec list --json` | 0 | Existing repository root; 13/13 tasks complete. |
| `openspec status --change add-ground-truth-model-regression --json` | 0 | All planning artifacts complete. |
| `openspec validate add-ground-truth-model-regression --strict` | 0 | Change valid before and after synchronization. |
| `openspec validate --specs` | 0 | 28 main specs passed. Existing long-description warnings remain. |
| Delta-to-main content comparison | 0 | Nine additions and two modifications match; unrelated content preserved. |
| Focused portable regression tests below | 0 | 36 tests passed. |
| `git diff --check` | 0 | No whitespace errors. |

The successful focused test command was:

```bash
docker run --rm --platform linux/amd64 --network none \
  --mount type=bind,source="$PWD",target=/src,readonly \
  -w /src/tests/tracking_regression/tests \
  drone-tracker-rk3576:humble-amd64-rknn2.3.2 \
  python3 -m unittest \
  test_tracking_scores test_variable_comparison test_configuration test_fixture \
  test_identity.InputIdentityTests test_identity.WorkloadIdentityTests \
  test_identity.DynamicIdentityTests.test_real_loader_alternative_content_and_locator_only_changes
```

An initial run using conda base Python lacked PyYAML and FFmpeg. Its scoring
module passed, but configuration, comparison, fixture, and identity module runs
exited 1 because those dependencies were unavailable. No packages were changed.
A direct container run of all five focused modules ran 37 tests and exited 1
because `test_actual_ros_middleware_and_missing_selector` requires the native
runner path supplied by CMake. That middleware test was excluded explicitly from
the subsequent 36-test portable command; it was not counted as passing.
The FFmpeg malformed-container diagnostic in the successful run came from the
intentional corrupted-fixture rejection test.

The complete SDK build, ARM middleware test, hardware checks, real-model
compatibility, and labeled board scoring were not rerun for this archival-only
operation. Earlier SDK evidence remains in [Tasks](./tasks.md) and the existing
verification summary. Those reports retain their original revision and platform
limits; this archive does not establish new board acceptance.
