# Proposal

## Why

Maintainers can measure whether the RK3576 replay publishes a tracking box, but they cannot tell from the report whether the box covers the balloon. The suite also ties model weights to the recording session, so it cannot measure how a replacement detector affects tracking on the same clip.

## What Changes

- Accept optional per-frame balloon labels in the recording case. Verify that the labels describe the selected recording frames, including when the labels come from a video excerpt.
- Report tracking coverage, placement, false tracks, and acquisition using the verified labels. Report success at two overlap cutoffs and distinguish frames with and without a balloon.
- Let each run choose the four compatible model files independently of the recording. Preserve the recorded model identities and use them as defaults.
- Add a model comparison that holds the replay inputs, tracker build, and execution conditions fixed. Only the model changes declared for the comparison can differ.
- For example, a case with one labeled balloon frame whose published box overlaps it by 0.62 currently reports a valid publication. With scoring enabled, that frame is a hit at the 0.50 cutoff and a miss at the 0.75 cutoff. A second model can be run on the same prepared case and compared using the same cutoffs.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `rk3576-tracking-regression` adds optional verified labels and controlled comparisons of model weights on the same replay inputs.

## Impact

The change affects the regression suite configuration, fixture preparation, isolated runner, evidence collection, and comparison reports in `tests/tracking_regression/`. It uses the existing RK3576 model loaders and published box diagnostics. Labeled videos, annotations, model weights, and board output remain external inputs and evidence. The deployment configuration and production tracking interfaces are outside this change.
