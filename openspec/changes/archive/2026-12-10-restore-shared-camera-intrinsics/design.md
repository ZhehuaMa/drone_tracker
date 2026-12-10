# Design

## Context

Changing a lens currently leaves RK3576 using static focal values unless users also replace pixel calibration. The intended outcome is one shared calculation for both ROS platforms, with the image center always determined by the pixels delivered to tracking. See [Proposal](./proposal.md) for the user-visible motivation.

Camera intrinsics are focal values and an image center that convert image pixels into camera directions. `src/drone_tracker_node.cpp:863` requires all four values explicitly on RK3576. The Jetson block at `src/drone_tracker_node.cpp:1008` always calculates them and ignores explicit focal overrides. The RK3576 line-of-sight estimator is constructed before the source reports its size, so its construction must move.

Original-camera recording freezes configuration in `FrameSourceConfig.camera_recording.identity` before source construction. The SC233HGS constructor copies it into a recording session. Regression preparation reads effective numeric `camera.fx/fy` from that identity. Merely moving the formula after source creation would leave recording metadata with unresolved placeholders.

RK3576 native camera sources prohibit resizing and return configured native dimensions. Video sources and Jetson can report delivered dimensions that differ from the reference camera dimensions. Existing standalone replay configurations are a separate explicit-calibration format and remain unchanged.

## Goals / Non-Goals

**Goals:**

- Resolve identical inputs through one portable calculation, independent of hardware SDKs.
- Preserve focal override precision, actual-image coordinates, and regression metadata.
- Finish calibration on the node-construction thread before capture or tracking can use it.
- Make configuration migration and invalid inputs clear.

**Non-Goals:**

- Runtime zoom updates, lens calibration, lens distortion, crop or binning inference, and separate horizontal/vertical physical pixel pitches.
- Changes to tracking algorithms, model preprocessing, frame ownership, queue policies, recording workers, or standalone replay schemas.
- Production-board acceptance using testing-board measurements.

## Decisions

### 1. One value-only resolver owns the formula

**Choice:** Add a portable helper under `src/`, with a plain input structure containing optional focal overrides, physical inputs, reference dimensions, and delivered dimensions. Return focal values, center, and per-axis provenance. Move or reuse `CameraIntrinsics` from the node header instead of defining a second incompatible representation. Use double precision throughout the calculation.

```text
base = focal_length_mm * 1000.0 / pixel_size_um
fx = supplied_fx, or base * delivered_width  / reference_width
fy = supplied_fy, or base * delivered_height / reference_height
cx = delivered_width  / 2.0
cy = delivered_height / 2.0
```

**Why:** This reuses Jetson's existing mathematics and permits SDK-free numerical tests. **Rejected alternative:** Copying the formula into the RK3576 branch. **Consequence:** Delete the platform-specific formula and explicit-four-value validation blocks; platform code only supplies input facts and lifecycle constraints. Explicit focal values are never rescaled.

Validate positive delivered dimensions and image-size query success. Validate only physical fields needed for a missing focal axis, then validate finite positive results. If both focal overrides are present, unused lens placeholders do not prevent focal resolution. The existing square-pixel and pure-resize assumptions remain explicit.

### 2. Presence comes from resolved ROS overrides

**Choice:** Determine whether a focal value was supplied from ROS's resolved startup parameter override map, which includes YAML and command-line overrides. Represent absence with `std::optional`; do not infer absence from `NaN`. Preserve the existing float-compatible physical parameter declarations while reading their values as double for calculation.

**Why:** A configured `.nan` or zero should identify an error rather than silently activate fallback. **Rejected alternative:** Using the current NaN declaration defaults as the only presence test. **Consequence:** Explicit invalid types and values fail with their parameter names. Existing Jetson configurations with explicit physical inputs continue working. ROS video derivation requires explicit lens, pixel size, and reference dimensions for the recording camera on both platforms; otherwise unknown video geometry would inherit unrelated camera defaults. Two valid focal overrides do not need those physical fields.

Both platforms calculate the center. Remove declarations and reads of ROS `camera.cx/cy`, and detect legacy overrides early enough to report removal guidance. Guard focal and physical geometry updates on both platforms with restart guidance. Other Jetson parameter behavior stays outside this change.

### 3. Resolve native camera geometry before freezing its recording identity

**Choice:** For RK3576 native camera input, resolve once using the configured native dimensions before building `camera_recording.identity`. After creating the source, require a successful positive image-size report matching those native dimensions. For video and Jetson input, resolve after querying actual delivered dimensions. Both paths call the same helper. Construct the line-of-sight estimator and tracking predictor only after final calibration is confirmed.

**Why:** Native RK3576 camera input already rejects resizing, so its delivered dimensions are known without opening a new recording interface. **Rejected alternatives:** Duplicating derivation in the recorder; adding a mutable post-construction recording-identity API; using requested output zeros as actual dimensions. **Consequence:** No new recording worker, callback, lock, or hardware dependency is needed. Unexpected native dimension mismatch fails node startup rather than recording a different calibration from the one used by tracking.

The startup sequence is:

1. Read parameters, detect supplied overrides, and validate deprecated center inputs.
2. For native RK3576 cameras, resolve the expected calibration and freeze effective recording identity.
3. Create the source and query actual delivered dimensions. Verify native camera agreement, or resolve video/Jetson calibration now.
4. Construct prediction and line-of-sight consumers using that one result.
5. Build diagnostic identity and allow normal service startup.

All calibration values are owned by the node and immutable after construction. The recorder receives an owned serialized snapshot. Existing source, model, recording-thread, and device-buffer ownership does not change. A failed query, invalid calculation, or mismatch must unwind the partially constructed source without starting capture.

### 4. Serialize effective values separately from configuration intent

**Choice:** In recording identity, skip unresolved raw `camera.fx/fy` entries and emit exactly one effective numeric entry for each of `camera.fx/fy/cx/cy`. Emit provenance and delivered dimensions under non-parameter metadata names such as `intrinsics.fx_source`, `intrinsics.fy_source`, and `intrinsics.delivered_width_px`. Retain physical inputs in the existing parameter snapshot. Add equivalent effective values and provenance to enabled diagnostic identity and startup logging.

**Why:** Existing regression preparation needs effective numbers, whereas provenance explains whether a focal value came from calibration or a physical calculation. **Rejected alternative:** Mutating ROS parameter values to hide that the user omitted them, or appending duplicate parameter keys. **Consequence:** Use round-trip double formatting. If scientific notation is produced, extend the narrow numeric parser in `tests/tracking_regression/prepare_fixture.py` and its tests so finite exponent-form numbers remain numeric. Do not forward provenance as ROS parameters.

The regression ROS runner currently forwards frozen `camera.cx/cy` in `tests/tracking_regression/main.cpp`. Compare any retained legacy center to half the prepared input dimensions, then omit those center fields when constructing the new node. Reject incompatible off-center legacy geometry with an explicit explanation rather than silently claiming an equivalent replay. Frozen metadata and historical evidence remain unchanged. Direct test fixture center overrides migrate to assertions about the calculated center.

### 5. Configuration and documentation show one default path

**Choice:** Comment out focal overrides and remove center entries in `rk3576_ar0234_camera_params.yaml`, `rk3576_sc233hgs_production_params.yaml`, and `rk3576_video_params.yaml`. Keep camera physical inputs and explain their units. Add invalid physical placeholders for the video template so a user fills the recording-camera lens, pixel size, and reference dimensions before deriving. Two explicitly enabled focal overrides can bypass those unused placeholders. Update launch descriptions and parameter/platform documentation.

**Why:** Defaults should follow the physical lens settings users already change. **Rejected alternative:** Keeping active static examples that take precedence over derivation. **Consequence:** A fully commented camera subsection must remain valid ROS YAML; remove an empty mapping or use an explicit empty mapping instead of YAML null. Keep standalone `replay_fp16.yaml`, `replay_int8.yaml`, and the standalone parser untouched.

### 6. Validate calculations and integration separately from optical accuracy

**Choice:** Add SDK-free calculation tests and injected-source ROS tests on both compile paths. Exercise recording identity with a fake native camera so SC233HGS hardware is not a precondition. Use the supported Docker build workflow and run relevant existing ROS, observation, regression fixture, and startup-cleanup tests. Record commands and actual exits in a retained validation report within this change.

**Why:** Numerical and metadata behavior can be proven without depending on detector quality. **Rejected alternative:** Treating a visible tracking box as proof that calibration is correct. **Consequence:** Check missing and partial focal overrides, explicit invalid values, odd image sizes, unequal scale ratios, native mismatch, failed size queries, runtime rejection, and template loading. Include one test proving prediction and line-of-sight output receive the same result.

On `ssh firefly`, discover board and sensor identity from live media topology and driver information before selecting a camera profile. Current generic `mvcam` naming is insufficient to assume AR0234. Use a supported identified camera if available; otherwise use a supported local MJPEG input for a targeted startup/ON/OFF test. Stop services only as needed under the user's authorization. Identify available model files and input hashes, and record board OS, kernel, toolchain, memory, storage, devices, permissions, deployed state, system runtime path, version, and checksum where relevant. Never replace the system RKNN Runtime. Compare the runtime against the pinned recipe baseline independently of `rknn_server`.

Testing-board checks establish testing-board behavior only. If camera hardware, models, a Jetson device, or a production board is unavailable, report the corresponding skipped checks and use the available portable or injected evidence without claiming that skipped acceptance passed.

## Risks / Trade-offs

- An off-center calibrated principal point is no longer a ROS input. Mitigation: reject legacy center inputs clearly and retain standalone replay's explicit format.
- Lens and pixel-size calculations approximate calibration and assume no unknown crop or binning. Mitigation: document assumptions and preserve focal overrides for measured values.
- Native dimensions could differ from the configured recording snapshot. Mitigation: fail startup on a size-query error or mismatch before capture.
- New calculated numbers could expose the old regression parser's decimal-only limitation. Mitigation: round-trip serialization and exponent-form fixture tests.
- Old ROS regression evidence can contain explicit center metadata. Mitigation: verify centered geometry before dropping legacy runtime inputs; preserve original evidence files.

## Migration Plan

1. Remove `camera.cx/cy` from ROS configurations. Remove or comment focal overrides to enable physical derivation, or retain positive measured focal overrides.
2. Fill recording-camera physical inputs when using the ROS video template for derivation. Keep reference dimensions tied to the pixel pitch rather than HDMI size.
3. Build and validate the new node and save source, configuration, model, and input identities with test evidence. Restart to apply lens changes.
4. For rollback, use the prior binary with its prior explicit-four-value RK3576 configuration. Do not deploy a derived-only new configuration to a binary that still requires all four explicit values.
