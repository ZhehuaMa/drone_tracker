# Spec Delta

## MODIFIED Requirements

### Requirement: Calibration remains fixed after startup

Both ROS platforms SHALL resolve calibration before starting capture or tracking. Runtime changes to focal overrides and physical geometry inputs SHALL be rejected with an instruction to restart. RK3576 image-space prediction SHALL use delivered-image pixel positions and their timestamps. It SHALL be independent of focal values and camera orientation.

#### Scenario: Runtime lens update

- **WHEN** an initialized node receives a change to `mv_camera.focal_length_mm`
- **THEN** the update fails and explains that applying the lens change requires a restart

#### Scenario: Different calibration with identical pixel inputs

- **WHEN** two RK3576 runs use different valid focal overrides but have identical delivered pixels, box measurements, and frame times
- **THEN** the image-space box predictions are the same and calibration metadata still reports each run's resolved values
