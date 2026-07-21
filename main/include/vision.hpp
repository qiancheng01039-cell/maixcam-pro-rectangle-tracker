#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>

#include "config.hpp"
#include "rect_types.hpp"

namespace rectcam {

using ToneLut = std::array<std::uint8_t, 256>;

struct RectangleGeometry {
    cv::Point2d center{};
    double diagonal_13 = 0.0;
    double diagonal_24 = 0.0;
};

struct FilteredRectangle {
    Rectangle rectangle{};
    cv::Point2d center{};
    double bounding_area = 0.0;
};

struct TemporalResult {
    std::optional<Rectangle> rectangle{};
    VisualStatus status = VisualStatus::kLost;
};

enum class DrawColorOrder {
    kBgr,
    kRgb,
};

cv::Point2d line_intersection(const cv::Point2d &a,
                              const cv::Point2d &b,
                              const cv::Point2d &c,
                              const cv::Point2d &d);

cv::Point2d perspective_circle_point(double angle,
                                     double radius_value,
                                     const cv::Point2d &center,
                                     double diagonal_13,
                                     double diagonal_24,
                                     const std::array<cv::Point, 4> &corners);

ToneLut make_tone_lut(double contrast_gain = config::kContrastGain,
                      double contrast_pivot = config::kContrastPivot,
                      int white_level = config::kDisplayWhiteLevel);

void apply_tone_lut(const cv::Mat &source,
                    cv::Mat &destination,
                    const ToneLut &lut);

void apply_tone_lut_in_place(cv::Mat &gray, const ToneLut &lut);

std::vector<Rectangle> detect_rectangles(
    cv::Mat &working_gray,
    cv::Size reference_size = cv::Size(config::kDetectionWidth,
                                       config::kDetectionHeight),
    cv::Point coordinate_offset = cv::Point(),
    double minimum_bbox_area = config::kMinimumArea,
    double minimum_bbox_side = config::kMinimumSide,
    cv::Mat *edge_buffer = nullptr,
    int gaussian_blur_size = config::kGaussianBlurSize);

std::vector<FilteredRectangle> filter_rectangles(
    const std::vector<Rectangle> &rectangles,
    int image_width = config::kDetectionWidth,
    int image_height = config::kDetectionHeight,
    double minimum_area = config::kMinimumArea,
    double minimum_side = config::kMinimumSide,
    double minimum_area_ratio = config::kMinimumAreaRatio,
    double aspect_minimum = config::kAspectMinimum,
    double aspect_maximum = config::kAspectMaximum);

std::vector<FilteredRectangle> merge_concentric(
    const std::vector<FilteredRectangle> &rectangles,
    double center_merge_distance = config::kCenterMergeDistance);

std::optional<Rectangle> select_best_rectangle(
    const std::vector<Rectangle> &rectangles);

std::optional<Rectangle> select_associated_rectangle(
    const std::vector<Rectangle> &rectangles,
    const Rectangle &predicted_rectangle,
    double minimum_iou = config::kAssociationMinimumIou,
    double maximum_center_ratio = config::kAssociationMaximumCenterRatio);

std::optional<cv::Rect> predict_rectangle_roi(
    const Rectangle &rectangle,
    cv::Size image_size = cv::Size(config::kDetectionWidth,
                                   config::kDetectionHeight),
    double scale = config::kRoiSearchScale,
    double minimum_margin = config::kRoiMinimumMargin,
    cv::Point2d center_offset = cv::Point2d());

Rectangle scale_rectangle(const Rectangle &rectangle,
                          double scale_x,
                          double scale_y);

RectangleGeometry rectangle_geometry(const Rectangle &rectangle);

double rectangle_polygon_area(const Rectangle &rectangle);

Observation rectangle_observation(const Rectangle &rectangle);

cv::Point2d draw_rectangle_overlay(
    cv::Mat &frame,
    const Rectangle &rectangle,
    bool *ok = nullptr,
    double circle_radius_ratio = config::kCircleRadiusRatio,
    int circle_segments = config::kCircleSegments,
    int thickness = config::kLineThickness,
    DrawColorOrder color_order = DrawColorOrder::kBgr);

void draw_text_overlays(cv::Mat &frame,
                        double fps,
                        const Rectangle *rectangle,
                        bool show_fps = true,
                        bool show_target_text = true,
                        VisualStatus status = VisualStatus::kOk,
                        DrawColorOrder color_order = DrawColorOrder::kBgr);

class TemporalRectangleHold {
public:
    explicit TemporalRectangleHold(
        std::uint32_t hold_ms = config::kVisionHoldMs);

    TemporalResult update(const std::optional<Rectangle> &measurement,
                          std::uint64_t now_ms);
    void reset();

    std::uint32_t hold_ms() const { return hold_ms_; }

private:
    std::uint32_t hold_ms_ = 0;
    std::uint64_t last_measurement_ms_ = 0;
    bool have_measurement_time_ = false;
    std::optional<Rectangle> last_rectangle_{};
};

// The two-input overload keeps 160x96 global search while using the original
// 320x192 pixels for locked ROI tracking and periodic long-range recovery.
// Results are returned in the 320x192 capture coordinate system.
class VisionProcessor {
public:
    VisionProcessor();

    VisionResult process(const cv::Mat &detection_gray, std::uint64_t now_ms);
    VisionResult process(const cv::Mat &detection_gray,
                         const cv::Mat &capture_gray,
                         std::uint64_t now_ms);
    void reset();

    const std::optional<Rectangle> &last_detection_rectangle() const
    {
        return last_lock_rectangle_;
    }

    cv::Point2d measured_velocity_pixels_per_ms() const
    {
        return measured_velocity_;
    }

private:
    VisionResult process_impl(const cv::Mat &detection_gray,
                              const cv::Mat *capture_gray,
                              std::uint64_t now_ms);
    std::vector<Rectangle> detect_full(const cv::Mat &detection_gray);
    std::vector<Rectangle> detect_roi_exact(const cv::Mat &detection_gray,
                                            const cv::Rect &roi);
    std::vector<Rectangle> detect_roi_fallback(const cv::Mat &detection_gray,
                                               const cv::Rect &roi);
    std::vector<Rectangle> detect_capture_full_fallback(
        const cv::Mat &capture_gray);
    std::vector<Rectangle> detect_capture_roi_exact(
        const cv::Mat &capture_gray,
        const cv::Rect &roi);
    std::vector<Rectangle> detect_capture_roi_fallback(
        const cv::Mat &capture_gray,
        const cv::Rect &roi);
    std::optional<Rectangle> select_best(
        const std::vector<Rectangle> &rectangles) const;
    std::optional<Rectangle> select_associated(
        const std::vector<Rectangle> &rectangles,
        const Rectangle &predicted,
        double maximum_center_ratio) const;
    std::optional<Rectangle> confirm_acquisition(
        const std::optional<Rectangle> &candidate,
        std::uint64_t now_ms);
    std::optional<Rectangle> confirm_high_resolution_acquisition(
        const std::optional<Rectangle> &candidate,
        std::uint64_t now_ms);
    Rectangle predict_from_last(std::uint64_t now_ms) const;
    void accept_measurement(const Rectangle &rectangle, std::uint64_t now_ms);
    void clear_lock_state();

    TemporalRectangleHold temporal_{};
    cv::Mat global_frame_{};
    cv::Mat global_edge_buffer_{};
    cv::Mat roi_frame_{};
    cv::Mat roi_edge_buffer_{};
    cv::Mat capture_global_frame_{};
    cv::Mat capture_global_edge_buffer_{};
    cv::Mat capture_roi_frame_{};
    cv::Mat capture_roi_edge_buffer_{};
    std::optional<Rectangle> pending_acquisition_{};
    std::uint64_t pending_acquisition_ms_ = 0;
    int pending_acquisition_count_ = 0;
    std::optional<Rectangle> pending_high_resolution_acquisition_{};
    std::uint64_t pending_high_resolution_acquisition_ms_ = 0;
    int pending_high_resolution_acquisition_count_ = 0;
    bool native_confirmation_retry_due_ = false;
    bool native_stale_recovery_attempted_ = false;
    std::optional<Rectangle> last_lock_rectangle_{};
    std::optional<cv::Point2d> last_measured_center_{};
    std::uint64_t last_lock_ms_ = 0;
    std::uint64_t last_measured_ms_ = 0;
    bool have_last_lock_time_ = false;
    bool have_last_measured_time_ = false;
    cv::Point2d measured_velocity_{};
    std::uint64_t frame_sequence_ = 0;
};

} // namespace rectcam
