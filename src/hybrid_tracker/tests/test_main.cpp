// 混合跟踪器单元测试（无 gtest 依赖，普通 main）
// 构建: colcon build --packages-select drone_tracker \
//        --cmake-args -DCMAKE_BUILD_TYPE=Release -DDRONE_TRACKER_BUILD_TESTS=ON
// 运行: ./build/drone_tracker/src/hybrid_tracker/hybrid_tracker_tests
#include <cstdio>
#include <cmath>
#include <vector>
#include <opencv2/opencv.hpp>

#include "dcf_tracker.h"
#include "yolo_detector.h"

static int failures = 0;
static int checks = 0;
#define CHECK(cond, msg) do { \
    ++checks; \
    if (!(cond)) { std::printf("FAIL: %s\n", msg); ++failures; } \
    else { std::printf("ok:   %s\n", msg); } \
} while (0)

// 在 center 处画一个高斯亮斑（模拟被跟踪目标）
static cv::Mat makeBlob(int w, int h, const cv::Point2f& center, float radius)
{
    cv::Mat img(h, w, CV_8UC1, cv::Scalar(30));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const float d2 = (x - center.x) * (x - center.x) + (y - center.y) * (y - center.y);
            const double v = 30.0 + 200.0 * std::exp(-d2 / (2.0 * radius * radius));
            img.at<uchar>(y, x) = static_cast<uchar>(std::min(255.0, v));
        }
    return img;
}

// ---------------------------------------------------------------------------
// GrayscaleDCF：合成亚像素平移 -> 定位误差 < 1px，PSR > 5
// ---------------------------------------------------------------------------
static void testDCF()
{
    GrayscaleDCF::Params p;
    GrayscaleDCF dcf(p);
    const cv::Point2f c0(100, 100);
    const cv::Size2f size(20, 20);
    dcf.init(makeBlob(200, 200, c0, 6.0f), c0, size);

    const cv::Point2f offsets[] = {
        {0, 0}, {2.5f, 0}, {-3.0f, 1.5f}, {0.5f, 0.5f}, {5.0f, -4.0f}, {0.0f, 6.0f}};
    double max_axis_err = 0;
    float min_psr = 1e9f;
    bool all_ok = true;
    for (const auto& off : offsets)
    {
        cv::Point2f center;
        float psr = 0.0f;
        const bool ok = dcf.update(makeBlob(200, 200, c0 + off, 6.0f), c0, size, center, psr);
        if (!ok)
        {
            all_ok = false;
            continue;
        }
        max_axis_err = std::max(max_axis_err, static_cast<double>(std::max(
            std::fabs(center.x - (c0.x + off.x)), std::fabs(center.y - (c0.y + off.y)))));
        min_psr = std::min(min_psr, psr);
        std::printf("      off=(%.1f,%.1f) err=(%.2f,%.2f) psr=%.1f\n",
            off.x, off.y, center.x - (c0.x + off.x), center.y - (c0.y + off.y), psr);
    }
    CHECK(all_ok, "DCF update trained after init");
    CHECK(max_axis_err < 1.0, "DCF localizes sub-pixel shifted blob < 1px per axis");
    CHECK(min_psr > 5.0f, "DCF PSR > 5 on clean blob");

    // 大位移（超出 max_div = 0.5*mean(size) = 10px 的搜索域之外）时响应峰
    // 应追踪到位移位置或给出低 PSR（重锚定由 NanoDcfTracker 负责，这里只验证
    // 滤波器本身仍产生合法输出）
    cv::Point2f center;
    float psr = 0.0f;
    const bool ok = dcf.update(makeBlob(200, 200, c0 + cv::Point2f(15, 12), 6.0f), c0, size, center, psr);
    CHECK(ok && center.x > 104 && center.x < 122 && psr >= 0.0f, "DCF large-displacement output sane");
}


// ---------------------------------------------------------------------------
// CenterKalmanFilter：enable_dcf=false 时的稳心滤波器
// ---------------------------------------------------------------------------
static void testCenterKF()
{
    CenterKalmanFilter::Params p;
    const int64_t dt_us = 33333; // ~30fps

    // (a) 静止目标 + 抖动测量：滤波输出的抖动显著小于测量抖动
    {
        CenterKalmanFilter kf(p);
        double m_var = 0, o_var = 0, m_sum = 0, o_sum = 0;
        int n = 0;
        for (int i = 0; i <= 400; ++i)
        {
            // 黄金角相位抖动（确定性伪随机，幅度 ~±1.5px）
            const double jx = 1.5 * std::sin(i * 2.399963);
            const double jy = 1.5 * std::cos(i * 1.855587);
            const cv::Point2f meas(100.0 + jx, 100.0 + jy);
            cv::Point2f out;
            if (i == 0)
            {
                kf.initialize(meas, 0);
                out = meas;
            }
            else
            {
                out = kf.update(meas, i * dt_us);
                if (i > 100) // 跳过收敛段
                {
                    m_sum += jx * jx + jy * jy;
                    const double ex = out.x - 100.0, ey = out.y - 100.0;
                    o_sum += ex * ex + ey * ey;
                    ++n;
                }
            }
        }
        m_var = m_sum / n;
        o_var = o_sum / n;
        std::printf("      jitter: meas_rms=%.3fpx filtered_rms=%.3fpx\n",
            std::sqrt(m_var), std::sqrt(o_var));
        CHECK(n == 300 && o_var < m_var * 0.8, "center KF reduces measurement jitter (>20%)");
    }

    // (b) 匀速目标：滤波输出紧跟真实位置（无明显滞后）
    {
        CenterKalmanFilter kf(p);
        const double v = 40.0; // px/s
        double max_err = 0;
        for (int i = 0; i <= 200; ++i)
        {
            const double t = i * dt_us * 1e-6;
            const cv::Point2f truth(100.0 + v * t, 100.0 + 0.5 * v * t);
            const cv::Point2f meas = truth; // 无噪声，检验模型跟踪
            if (i == 0)
                kf.initialize(meas, 0);
            else
            {
                const cv::Point2f out = kf.update(meas, i * dt_us);
                if (i > 50)
                    max_err = std::max(max_err, static_cast<double>(
                        std::max(std::fabs(out.x - truth.x), std::fabs(out.y - truth.y))));
            }
        }
        CHECK(max_err < 1.0, "center KF tracks constant velocity < 1px lag");
    }

    // (c) predictOnly 只读：不改变滤波状态
    {
        CenterKalmanFilter kf(p);
        kf.initialize(cv::Point2f(50, 60), 0);
        kf.update(cv::Point2f(52, 61), dt_us);
        const cv::Point2f a = kf.predictOnly(2 * dt_us);
        const cv::Point2f b = kf.predictOnly(2 * dt_us);
        const double drift = std::fabs(a.x - b.x) + std::fabs(a.y - b.y);
        CHECK(drift == 0.0, "predictOnly is read-only");
    }
}

// ---------------------------------------------------------------------------
// 自适应重叠切片
// ---------------------------------------------------------------------------
static void testTiles()
{
    auto tiles = YoloV8Detector::createOverlappingTiles(960, 960, 0.2f);
    CHECK(tiles.size() == 4, "960x960 -> 4 tiles (2x2)");
    bool covers_tl = false, covers_br = false, in_bounds = true;
    for (const auto& t : tiles)
    {
        if (t.contains(cv::Point(0, 0))) covers_tl = true;
        if (t.contains(cv::Point(959, 959))) covers_br = true;
        if (t.x < 0 || t.y < 0 || t.x + t.width > 960 || t.y + t.height > 960) in_bounds = false;
    }
    CHECK(covers_tl && covers_br && in_bounds, "960x960 tiles cover corners and stay in bounds");
    CHECK(std::abs(tiles[0].width - 534) <= 1, "first tile width ~534 (Python parity)");

    tiles = YoloV8Detector::createOverlappingTiles(1920, 1200, 0.2f);
    CHECK(tiles.size() == 6, "1920x1200 -> 6 tiles (2x3)");
    int rows = 0, cols = 0;
    std::vector<int> ys, xs;
    for (const auto& t : tiles)
    {
        if (std::find(ys.begin(), ys.end(), t.y) == ys.end()) ys.push_back(t.y);
        if (std::find(xs.begin(), xs.end(), t.x) == xs.end()) xs.push_back(t.x);
    }
    CHECK(ys.size() == 2 && xs.size() == 3, "1920x1200 tiles form a 2x3 grid");
}

int main()
{
    std::printf("== GrayscaleDCF ==\n");
    testDCF();
    std::printf("== CenterKalmanFilter ==\n");
    testCenterKF();
    std::printf("== createOverlappingTiles ==\n");
    testTiles();

    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
