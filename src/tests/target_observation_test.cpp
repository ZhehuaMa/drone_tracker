#include "target_observation.h"
#include <iostream>

namespace {
void require(bool condition, const char *message) {
    if (!condition) { throw std::runtime_error(message); }
}
void test() {
    TargetObservationBuilder builder{};
    cv::Rect2d box{758.25, 465.125, 20.5, 30.25};
    vision_msgs::msg::Detection2D bbox{};

    require(builder.build(&box, 1000000001, true, bbox), "first observation suppressed");
    require(bbox.id == "reanchored", "initialization marker missing");
    require(bbox.header.stamp.nanosec == 1, "nanosecond timestamp lost");
    require(bbox.header.frame_id == "camera_frame", "valid frame id missing");
    require(bbox.bbox.center.position.x == 768.5 && bbox.bbox.center.position.y == 480.25
        && bbox.bbox.size_x == 20.5 && bbox.bbox.size_y == 30.25, "fractional box lost");

    box.x += 10;
    require(builder.build(&box, 1100000000, false, bbox) && bbox.id.empty(),
        "marker persisted to ordinary box");
    require(!builder.build(&box, 1100000000, true, bbox), "duplicate reanchor published");
    require(builder.build(nullptr, 1150000000, false, bbox)
        && bbox.header.frame_id.empty() && bbox.id.empty(), "invalid observation valid");

    box.x += 10;
    require(builder.build(&box, 1200000000, false, bbox) && bbox.id == "reanchored",
        "pending re-anchor marker was lost");
    require(builder.build(&box, 1300000000, false, bbox) && bbox.id.empty(),
        "marker was not consumed by the next valid box");

    box.width = 0;
    require(builder.build(&box, 1400000000, false, bbox)
        && bbox.header.frame_id.empty() && bbox.id.empty(), "empty clipped box valid");

    require(!builder.build(&box, 1400000000, true, bbox), "duplicate clipped re-anchor published");
    box.width = 20.5;
    require(builder.build(&box, 1400001001, false, bbox) && bbox.id == "reanchored",
        "clipped re-anchor did not survive suppression");
    require(builder.offStamp(1400001002) == 1400002001 && builder.offStamp(1400002999) == 1400002999,
        "OFF timestamp lost nanoseconds or failed to advance by a microsecond");
    builder.reset();
    require(builder.build(&box, 1500000000, true, bbox) && bbox.id == "reanchored",
        "new round re-anchor not marked");
    require(!builder.build(&box, 1500000000, true, bbox), "new round duplicate re-anchor published");
    builder.reset();
    require(builder.build(&box, 500000000, false, bbox) && bbox.id.empty(),
        "round reset retained marker or timestamp guard");
}
} // namespace
int main() {
    try { test(); } catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
