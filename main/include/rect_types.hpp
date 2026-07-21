#pragma once

#include <array>
#include <cstdint>

#include <opencv2/core.hpp>

namespace rectcam {

struct Rectangle {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    std::array<cv::Point, 4> corners{};

    bool valid() const { return width > 0 && height > 0; }
};

enum class VisualStatus {
    kOk,
    kHold,
    kLost,
};

struct Observation {
    bool valid = false;
    cv::Point2d center{};
    double polygon_area = 0.0;
};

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
