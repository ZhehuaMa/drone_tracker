# Spec Delta

## MODIFIED Requirements

### Requirement: 观测启动配置与实际像素一致

RK3576 SHALL provide fixed startup parameters `publish_prediction=false` and `los.rate_filter_tau=0.12` seconds. The filter time constant, `tau`, SHALL be finite and nonnegative. Runtime changes SHALL be rejected. Line-of-sight output, which describes the camera-to-target direction, and the tracking predictor SHALL share the resolved calibration from `camera-intrinsics`. Focal values SHALL be finite and positive; the center SHALL be calculated from delivered-image dimensions. Explicit focal overrides MUST NOT be scaled again by nominal camera output or HDMI dimensions. Actual delivered dimensions SHALL determine box clipping. The system MUST NOT introduce `enable_preview` or expand ROS image publication to before ON or after OFF.

#### Scenario: 原像素内参与不同 HDMI 尺寸
- **WHEN** input is 1920 by 1200, focal overrides are `fx=1333.3`, `fy=1300`, and HDMI output is 720 by 480
- **THEN** prediction and line-of-sight output both use focal values `1333.3` and `1300`, calculated center `(960,600)`, and clipping dimensions 1920 by 1200 without HDMI scaling

#### Scenario: 非法或运行期参数
- **WHEN** startup `tau` is negative or nonfinite, or an initialized node receives a change to `tau` or `publish_prediction`
- **THEN** invalid startup fails explicitly and runtime updates fail with restart guidance rather than reporting success while retaining old values

#### Scenario: Calculated calibration is shared
- **WHEN** native 1920 by 1200 input uses a 4 mm lens and 3 micrometer pixels with no focal overrides
- **THEN** prediction and line-of-sight output both use focal values near `1333.3333333333333` and center `(960,600)`
