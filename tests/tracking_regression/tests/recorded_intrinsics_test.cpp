#include "recorded_intrinsics.h"

#include <iostream>

int main() {
    try {
        auto parameters{YAML::Load("{camera.cx: 320.5, camera.cy: 240.5}")};
        tracking_regression::validateRecordedCenter(parameters, 641, 481);
        tracking_regression::validateRecordedCenter(YAML::Load("{}"), 641, 481);
        for (const char *value : {"320.0", ".nan", ".inf"}) {
            parameters["camera.cx"] = YAML::Load(value);
            bool rejected{};
            try { tracking_regression::validateRecordedCenter(parameters, 641, 481); }
            catch (const std::invalid_argument &) { rejected = true; }
            if (!rejected) { throw std::runtime_error("Incompatible recorded center accepted"); }
        }
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
