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

// 256 项灰度查找表只供显示线程使用；检测始终读取未经 LUT 修改的原始灰度。
using ToneLut = std::array<std::uint8_t, 256>;

struct RectangleGeometry {
    // 两条对角线交点作为透视矩形中心，对角线长度用于绘制随透视变化的圆。
    cv::Point2d center{};
    double diagonal_13 = 0.0;
    double diagonal_24 = 0.0;
};

struct FilteredRectangle {
    // 通过面积、边长和宽高比检查后的候选，并缓存中心/包围面积减少重复计算。
    Rectangle rectangle{};
    cv::Point2d center{};
    double bounding_area = 0.0;
};

struct TemporalResult {
    // rectangle 在 OK/HOLD 时可能存在；status 明确区分真测量与历史显示。
    std::optional<Rectangle> rectangle{};
    VisualStatus status = VisualStatus::kLost;
};

enum class DrawColorOrder {
    // OpenCV 默认把三个颜色通道解释成蓝、绿、红。
    kBgr,
    // Maix 图像接口某些路径按红、绿、蓝解释，绘制前需要交换首尾通道。
    kRgb,
};

// 求两条直线 AB 与 CD 的交点。若近似平行，为避免除零返回两条线起点的中点。
cv::Point2d line_intersection(const cv::Point2d &a,
                              const cv::Point2d &b,
                              const cv::Point2d &c,
                              const cv::Point2d &d);

// 在透视矩形内部计算“看起来仍是圆”的采样点，用于屏幕瞄准圈。
// angle 为弧度，radius_value 为相对半径；本函数只画提示，不参与目标检测。
cv::Point2d perspective_circle_point(double angle,
                                     double radius_value,
                                     const cv::Point2d &center,
                                     double diagonal_13,
                                     double diagonal_24,
                                     const std::array<cv::Point, 4> &corners);

// 生成显示灰度 LUT。LUT 是 0..255 到新灰度值的对照表，逐像素查表比重复公式快。
ToneLut make_tone_lut(double contrast_gain = config::kContrastGain,
                      double contrast_pivot = config::kContrastPivot,
                      int white_level = config::kDisplayWhiteLevel);

void apply_tone_lut(const cv::Mat &source,
                    cv::Mat &destination,
                    const ToneLut &lut);

void apply_tone_lut_in_place(cv::Mat &gray, const ToneLut &lut);

// 严格矩形检测：模糊降噪 -> Canny 边缘 -> 外轮廓 -> 四边形逼近 -> 凸性/直角验证。
std::vector<Rectangle> detect_rectangles(
    cv::Mat &working_gray,
    cv::Size reference_size = cv::Size(config::kDetectionWidth,
                                       config::kDetectionHeight),
    cv::Point coordinate_offset = cv::Point(),
    double minimum_bbox_area = config::kMinimumArea,
    double minimum_bbox_side = config::kMinimumSide,
    cv::Mat *edge_buffer = nullptr,
    int gaussian_blur_size = config::kGaussianBlurSize);

// 上述检测函数会原地复用 working_gray 及 edge_buffer 以减少热路径分配；
// 输出坐标已加 coordinate_offset，可直接映射回 ROI 所在的父图坐标系。

std::vector<FilteredRectangle> filter_rectangles(
    const std::vector<Rectangle> &rectangles,
    int image_width = config::kDetectionWidth,
    int image_height = config::kDetectionHeight,
    double minimum_area = config::kMinimumArea,
    double minimum_side = config::kMinimumSide,
    double minimum_area_ratio = config::kMinimumAreaRatio,
    double aspect_minimum = config::kAspectMinimum,
    double aspect_maximum = config::kAspectMaximum);

// 过滤先验证绝对尺寸，再验证相对面积和宽高比。任何门限放宽都必须同时回归圆形、
// 椭圆和跨画面大轮廓等负样本，不能只看召回率。

// 把中心接近的内外边框合并。靶纸黑框常产生两条轮廓，不合并会重复计数。
std::vector<FilteredRectangle> merge_concentric(
    const std::vector<FilteredRectangle> &rectangles,
    double center_merge_distance = config::kCenterMergeDistance);

// 无历史目标时从全部候选选择最合理矩形；有历史目标时应优先使用关联函数。
std::optional<Rectangle> select_best_rectangle(
    const std::vector<Rectangle> &rectangles);

// 依据 IoU、中心距离和面积变化，从当前候选中找与上一目标最相似者，防止跳框。
std::optional<Rectangle> select_associated_rectangle(
    const std::vector<Rectangle> &rectangles,
    const Rectangle &predicted_rectangle,
    double minimum_iou = config::kAssociationMinimumIou,
    double maximum_center_ratio = config::kAssociationMaximumCenterRatio);

// 根据上一目标和预测中心生成下一帧搜索 ROI。返回空表示 ROI 无效或越界。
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

// 将矩形、对角线和中心圈绘制到显示图。color_order 只影响颜色解释。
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

// 一个很小的时间状态机：有测量时保存；短时漏检返回 HOLD；超时返回 LOST。
// HOLD 里的矩形只能用于显示和预测，不能伪装成当前帧真实测量。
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

// VisionProcessor 是完整检测调度器。调用者每帧提供 160x96 灰度图；可选同时提供
// 320x192 原图，使处理器在锁定后进行高分辨率 ROI 检测和远距小目标恢复。
// 类内部缓存图像和轮廓工作区，避免每帧重复申请内存造成耗时抖动。双输入版本的
// 结果统一返回 320x192 采集坐标，调用者无需判断候选来自哪一种分辨率。
class VisionProcessor {
public:
    VisionProcessor();

    // 低清入口，用于测试或没有原图的场景；now_ms 必须单调递增。
    VisionResult process(const cv::Mat &detection_gray, std::uint64_t now_ms);
    // 双分辨率入口：capture_gray 是 320x192，detection_gray 是其 160x96 缩小图。
    // 返回结构记录本帧走过哪些路径，便于定位 FPS 和漏检原因。
    VisionResult process(const cv::Mat &detection_gray,
                         const cv::Mat &capture_gray,
                         std::uint64_t now_ms);
    // 清除锁定、候选确认、速度、计时和缓存状态；相机重启或严重异常后调用。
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
    // process_impl 按“锁定 ROI -> 弱边恢复 -> 高分辨率恢复 -> 低清全局”的优先级
    // 调度检测。顺序直接影响远距召回和算力，维护时不能随意交换。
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
    // 首次看到候选不立即锁定；连续两帧关联成功才接受，降低单帧噪声误锁。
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
