#include "camera_intrinsics.h"

#include <algorithm>
#include <iostream>
#include <limits>

namespace {
void require(bool condition, const char *message) {
    if (!condition) { throw std::runtime_error(message); }
}
void close(double actual, double expected) {
    require(std::abs(actual - expected) < 1e-10 * std::max(1.0, expected), "Incorrect camera geometry");
}
void rejects(const CameraIntrinsicsInput &input, const char *name) {
    try { resolveCameraIntrinsics(input); }
    catch (const std::invalid_argument &error) {
        require(std::string{error.what()}.find(name) != std::string::npos, "Missing parameter diagnostic");
        return;
    }
    throw std::runtime_error("Invalid camera geometry accepted");
}
} // namespace

int main() {
    try {
        CameraIntrinsicsInput input{{}, {}, 4.0, 3.0, 1920, 1200, 1920, 1200};
        auto result{resolveCameraIntrinsics(input)};
        close(result.fx, 4000.0 / 3); close(result.fy, 4000.0 / 3);
        require(result.px == 960 && result.py == 600 && !result.fx_supplied, "Native center or provenance");
        input.focal_length_mm = 8;
        close(resolveCameraIntrinsics(input).fx, 8000.0 / 3);
        input.focal_length_mm = 4;
        input.delivered_width = 960; input.delivered_height = 300;
        result = resolveCameraIntrinsics(input);
        close(result.fx, 2000.0 / 3); close(result.fy, 1000.0 / 3);
        input.fx = 900;
        result = resolveCameraIntrinsics(input);
        require(result.fx == 900 && result.fx_supplied && !result.fy_supplied, "Partial override changed");
        close(result.fy, 1000.0 / 3);
        input.fy = 901;
        input.pixel_size_um = 0; input.focal_length_mm = 0;
        input.reference_width = 0; input.reference_height = 0;
        input.delivered_width = 641; input.delivered_height = 481;
        result = resolveCameraIntrinsics(input);
        require(result.fx == 900 && result.fy == 901 && result.px == 320.5 && result.py == 240.5,
            "Unused physical placeholders or odd center");
        for (double invalid : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN(),
                               std::numeric_limits<double>::infinity()}) {
            input.fx = invalid; rejects(input, "camera.fx");
        }
        input.fx = 900; input.fy.reset(); rejects(input, "mv_camera.focal_length_mm");
        input.focal_length_mm = 4; rejects(input, "mv_camera.pixel_size_um");
        input.pixel_size_um = 3; rejects(input, "mv_camera.height_px");
        input.reference_height = 1200;
        input.pixel_size_um = std::numeric_limits<double>::denorm_min(); rejects(input, "calculated camera.fy");
        input.fy = 901; input.delivered_width = 0; rejects(input, "dimensions");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
