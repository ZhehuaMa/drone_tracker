#ifndef DRONE_TRACKER_CAMERA_INTRINSICS_H
#define DRONE_TRACKER_CAMERA_INTRINSICS_H

#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>

/** @brief Effective geometry in delivered-image pixels, frozen before capture starts. */
struct CameraIntrinsics {
    double fx{}, fy{}, px{}, py{};
    bool fx_supplied{}, fy_supplied{};
    int width{}, height{};
};

/** @brief Physical sensor geometry assumes square pixels and resizing without cropping. */
struct CameraIntrinsicsInput {
    std::optional<double> fx{}, fy{};
    double focal_length_mm{}, pixel_size_um{};
    int reference_width{}, reference_height{}, delivered_width{}, delivered_height{};
};

/** @brief Resolve each focal axis independently; explicit invalid values never trigger fallback. */
inline CameraIntrinsics resolveCameraIntrinsics(const CameraIntrinsicsInput &input) {
    if (input.delivered_width <= 0 || input.delivered_height <= 0) {
        throw std::invalid_argument("Input source must report positive delivered image dimensions");
    }
    const auto positive{[](double value, const char *name) {
        if (!std::isfinite(value) || value <= 0) {
            throw std::invalid_argument(std::string{name} + " must be finite and positive");
        }
    }};
    if (input.fx) { positive(*input.fx, "camera.fx"); }
    if (input.fy) { positive(*input.fy, "camera.fy"); }
    double base{};
    if (!input.fx || !input.fy) {
        positive(input.focal_length_mm, "mv_camera.focal_length_mm");
        positive(input.pixel_size_um, "mv_camera.pixel_size_um");
        base = input.focal_length_mm * 1000.0 / input.pixel_size_um;
    }
    const auto axis{[&](const std::optional<double> &supplied, int reference, int delivered,
                       const char *reference_name, const char *result_name) {
        if (supplied) { return *supplied; }
        positive(reference, reference_name);
        const double value{base * (static_cast<double>(delivered) / reference)};
        positive(value, result_name);
        return value;
    }};
    return {axis(input.fx, input.reference_width, input.delivered_width, "mv_camera.width_px", "calculated camera.fx"),
        axis(input.fy, input.reference_height, input.delivered_height, "mv_camera.height_px", "calculated camera.fy"),
        input.delivered_width / 2.0, input.delivered_height / 2.0,
        input.fx.has_value(), input.fy.has_value(), input.delivered_width, input.delivered_height};
}

#endif // DRONE_TRACKER_CAMERA_INTRINSICS_H
