#pragma once

#include <array>
#include <cstdint>

#include <opencv2/core.hpp>

namespace rectcam {

// 轴对齐包围框及按顺序排列的四个透视角点。x/y/width/height 均位于当前处理图像
// 的像素坐标系；调用 valid() 只能判断尺寸，不代表几何过滤已经通过。
struct Rectangle {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    std::array<cv::Point, 4> corners{};

    bool valid() const { return width > 0 && height > 0; }
};

enum class VisualStatus {
    // 当前帧有可信测量，控制器可以更新滤波器。
    kOk,
    // 当前帧漏检但仍在短时保持窗内，只允许依据历史状态预测。
    kHold,
    // 保持窗已过或从未锁定，控制器必须停止输出。
    kLost,
};

// 视觉到控制模块的轻量观测：center 为采集图坐标，polygon_area 用于距离估计。
struct Observation {
    bool valid = false;
    cv::Point2d center{};
    double polygon_area = 0.0;
};

// 每一帧的检测结果及路径遥测。measurement 只在有真实候选时有效；display 可在
// HOLD 中保留最后矩形用于屏幕提示，但不能当作新的控制测量。
struct VisionResult {
    bool has_measurement = false;
    Rectangle measurement{};
    bool has_display = false;
    Rectangle display{};
    VisualStatus status = VisualStatus::kLost;
    bool roi_attempted = false;
    bool roi_exact_used = false;
    bool roi_fallback_attempted = false;
    bool roi_fallback_used = false;
    bool global_attempted = false;
    bool low_global_attempted = false;
    bool low_global_candidate = false;
    bool low_global_used = false;
    bool native_global_attempted = false;
    bool native_global_candidate = false;
    bool native_global_used = false;
    bool recovered = false;
};

inline const char *visual_status_name(VisualStatus status)
{
    switch (status) {
    case VisualStatus::kOk:
        return "OK";
    case VisualStatus::kHold:
        return "HOLD";
    case VisualStatus::kLost:
    default:
        return "LOST";
    }
}

} // namespace rectcam
