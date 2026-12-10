#ifndef TRACKING_REGRESSION_RECORDED_INTRINSICS_H
#define TRACKING_REGRESSION_RECORDED_INTRINSICS_H

#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <yaml-cpp/yaml.h>

namespace tracking_regression {
/** @brief Preserve historical evidence but reject geometry that the centered ROS node cannot reproduce. */
inline void validateRecordedCenter(const YAML::Node &parameters, int width, int height) {
    for (const auto &axis : {std::pair<const char *, double>{"camera.cx", width / 2.0},
                             std::pair<const char *, double>{"camera.cy", height / 2.0}}) {
        if (!parameters[axis.first]) { continue; }
        const double value{parameters[axis.first].as<double>()};
        if (!std::isfinite(value) || value != axis.second) {
            throw std::invalid_argument(std::string{axis.first}
                + ": recorded off-center geometry cannot be reproduced by the centered ROS node");
        }
    }
}
} // namespace tracking_regression

#endif // TRACKING_REGRESSION_RECORDED_INTRINSICS_H
