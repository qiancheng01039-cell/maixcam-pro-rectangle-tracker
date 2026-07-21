#include "vision.hpp"

// 本文件是视觉算法主体。每一帧的通俗处理流程如下：
// 1. 相机给出 320x192 单通道灰度图，主循环缩小成 160x96 搜索图；
// 2. 未锁定时在低清全图找四边形，并周期性用原图补查很小的远距目标；
// 3. 锁定后只在预测 ROI 内搜索，减少要处理的像素和干扰物；
// 4. 严格四边形失败时，仅在小 ROI 内启用低阈值弱边缘恢复；
// 5. 新目标要连续两帧确认，短暂漏检进入 HOLD，超时才进入 LOST。
// 所有检测都只使用原始灰度，屏幕对比度 LUT 不会污染算法输入。

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>

#include <opencv2/imgproc.hpp>

namespace rectcam {
namespace {

constexpr double kGeometryEpsilon = 1.0e-9;
constexpr double kPi = 3.141592653589793238462643383279502884;

// 毫秒计数最终会回绕。先转成 32 位再做无符号减法，可正确处理短时间跨回绕。
std::uint32_t elapsed_tick_ms(std::uint64_t now_ms, std::uint64_t then_ms)
{
    return static_cast<std::uint32_t>(now_ms) -
           static_cast<std::uint32_t>(then_ms);
}

// cv::Mat 是 OpenCV 的图像容器；CV_8UC1 表示每像素 8 位、只有一个灰度通道。
// 在入口立刻检查，可把格式错误变成清晰异常，而不是后面随机崩溃或识别全错。
void require_gray_u8(const cv::Mat &frame, const char *name)
{
    if (frame.empty() || frame.type() != CV_8UC1) {
        throw std::invalid_argument(std::string(name) +
                                    " must be a non-empty CV_8UC1 image");
    }
}

void require_drawable_u8(const cv::Mat &frame)
{
    if (frame.empty() || frame.depth() != CV_8U ||
        (frame.channels() != 1 && frame.channels() != 3)) {
        throw std::invalid_argument(
            "drawing destination must be a non-empty 8-bit gray or BGR image");
    }
}

// 把浮点像素坐标转换为整数，使用“到偶数舍入”消除长期总向同一边取整的偏差。
int round_to_int(double value)
{
    if (!std::isfinite(value) ||
        value < static_cast<double>(std::numeric_limits<int>::min()) ||
        value > static_cast<double>(std::numeric_limits<int>::max())) {
        throw std::overflow_error("rounded rectangle coordinate is out of range");
    }
    const double lower = std::floor(value);
    const double fraction = value - lower;
    if (fraction < 0.5) {
        return static_cast<int>(lower);
    }
    if (fraction > 0.5) {
        return static_cast<int>(lower + 1.0);
    }
    const auto lower_integer = static_cast<long long>(lower);
    return static_cast<int>((lower_integer % 2LL) == 0LL
                                ? lower_integer
                                : lower_integer + 1LL);
}

std::uint8_t rounded_u8(float value)
{
    const float clipped = std::max(0.0F, std::min(255.0F, value));
    return static_cast<std::uint8_t>(round_to_int(clipped));
}

// 计算一个角两条边的夹角余弦。矩形应接近 90 度，因此余弦绝对值应接近 0。
double corner_cosine(const cv::Point &previous,
                     const cv::Point &vertex,
                     const cv::Point &following)
{
    const double dx1 = static_cast<double>(previous.x - vertex.x);
    const double dy1 = static_cast<double>(previous.y - vertex.y);
    const double dx2 = static_cast<double>(following.x - vertex.x);
    const double dy2 = static_cast<double>(following.y - vertex.y);
    const double denominator =
        std::sqrt((dx1 * dx1 + dy1 * dy1) *
                  (dx2 * dx2 + dy2 * dy2)) +
        1.0e-10;
    return (dx1 * dx2 + dy1 * dy2) / denominator;
}

// IoU=交集面积/并集面积，范围 0..1。越接近 1，两个矩形越像同一个目标。
double bounding_box_iou(const Rectangle &first, const Rectangle &second)
{
    const double left = std::max(first.x, second.x);
    const double top = std::max(first.y, second.y);
    const double right = std::min(first.x + first.width,
                                  second.x + second.width);
    const double bottom = std::min(first.y + first.height,
                                   second.y + second.height);
    const double intersection = std::max(0.0, right - left) *
                                std::max(0.0, bottom - top);
    const double first_area =
        std::max(0.0, static_cast<double>(first.width) * first.height);
    const double second_area =
        std::max(0.0, static_cast<double>(second.width) * second.height);
    const double union_area = first_area + second_area - intersection;
    return union_area > kGeometryEpsilon ? intersection / union_area : 0.0;
}

Rectangle translated_rectangle(const Rectangle &rectangle,
                               double offset_x,
                               double offset_y)
{
    Rectangle translated = rectangle;
    const int dx = round_to_int(offset_x);
    const int dy = round_to_int(offset_y);
    translated.x += dx;
    translated.y += dy;
    for (cv::Point &point : translated.corners) {
        point.x += dx;
        point.y += dy;
    }
    return translated;
}

cv::Scalar draw_color(const cv::Mat &frame,
                      const std::array<int, 3> &bgr,
                      DrawColorOrder color_order)
{
    if (frame.channels() == 1) {
        const int gray = round_to_int(0.114 * bgr[0] + 0.587 * bgr[1] +
                                     0.299 * bgr[2]);
        return cv::Scalar(gray);
    }
    if (color_order == DrawColorOrder::kRgb) {
        return cv::Scalar(bgr[2], bgr[1], bgr[0]);
    }
    return cv::Scalar(bgr[0], bgr[1], bgr[2]);
}

} // namespace

cv::Point2d line_intersection(const cv::Point2d &a,
                              const cv::Point2d &b,
                              const cv::Point2d &c,
                              const cv::Point2d &d)
{
    const double denominator = (d.y - c.y) * (b.x - a.x) -
                               (d.x - c.x) * (b.y - a.y);
    if (std::abs(denominator) < kGeometryEpsilon) {
        return cv::Point2d((a.x + c.x) * 0.5, (a.y + c.y) * 0.5);
    }
    const double ua = ((d.x - c.x) * (a.y - c.y) -
                       (d.y - c.y) * (a.x - c.x)) /
                      denominator;
    return cv::Point2d(a.x + ua * (b.x - a.x),
                       a.y + ua * (b.y - a.y));
}

cv::Point2d perspective_circle_point(
    double angle,
    double radius_value,
    const cv::Point2d &center,
    double diagonal_13,
    double diagonal_24,
    const std::array<cv::Point, 4> &corners)
{
    if (diagonal_13 <= kGeometryEpsilon ||
        diagonal_24 <= kGeometryEpsilon) {
        throw std::invalid_argument("rectangle diagonals must be non-zero");
    }
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    const double vx =
        static_cast<double>(corners[0].x - corners[2].x) / diagonal_13 *
            cosine +
        static_cast<double>(corners[1].x - corners[3].x) / diagonal_24 * sine;
    const double vy =
        static_cast<double>(corners[0].y - corners[2].y) / diagonal_13 *
            cosine +
        static_cast<double>(corners[1].y - corners[3].y) / diagonal_24 * sine;
    return cv::Point2d(center.x + vx * radius_value * 0.5,
                       center.y + vy * radius_value * 0.5);
}

// 预先为 256 个灰度值计算显示结果。后续每帧只查表，避免逐像素做浮点运算。
ToneLut make_tone_lut(double contrast_gain,
                      double contrast_pivot,
                      int white_level)
{
    if (!std::isfinite(contrast_gain) || contrast_gain <= 0.0) {
        throw std::invalid_argument("contrast gain must be positive and finite");
    }
    if (!std::isfinite(contrast_pivot) || contrast_pivot < 0.0 ||
        contrast_pivot > 255.0) {
        throw std::invalid_argument("contrast pivot must be within 0..255");
    }
    if (white_level <= 0 || white_level > 255) {
        throw std::invalid_argument("white level must be within 1..255");
    }

    const float gain = static_cast<float>(contrast_gain);
    const float pivot = static_cast<float>(contrast_pivot);
    const float white_gain = static_cast<float>(white_level) / 255.0F;
    ToneLut lut{};
    for (int value = 0; value < 256; ++value) {
        const float adjusted =
            (static_cast<float>(value) - pivot) * gain + pivot;
        const std::uint8_t contrast_value = rounded_u8(adjusted);
        lut[static_cast<std::size_t>(value)] =
            rounded_u8(static_cast<float>(contrast_value) * white_gain);
    }
    return lut;
}

void apply_tone_lut(const cv::Mat &source,
                    cv::Mat &destination,
                    const ToneLut &lut)
{
    require_gray_u8(source, "tone source");
    const cv::Mat lut_image(1,
                            static_cast<int>(lut.size()),
                            CV_8UC1,
                            const_cast<std::uint8_t *>(lut.data()));
    cv::LUT(source, lut_image, destination);
}

void apply_tone_lut_in_place(cv::Mat &gray, const ToneLut &lut)
{
    apply_tone_lut(gray, gray, lut);
}

// 严格检测的输入是可修改灰度工作图。函数先用 3x3 GaussianBlur 消除单像素噪声，
// 再用 Canny 把亮度变化变成边缘。findContours 找封闭轮廓，approxPolyDP 把许多
// 轮廓点压缩成四个角。最后检查凸性、面积、边长和四个近似直角，才输出矩形。
std::vector<Rectangle> detect_rectangles(cv::Mat &working_gray,
                                         cv::Size reference_size,
                                         cv::Point coordinate_offset,
                                         double minimum_bbox_area,
                                         double minimum_bbox_side,
                                         cv::Mat *edge_buffer,
                                         int gaussian_blur_size)
{
    require_gray_u8(working_gray, "detector frame");
    if (reference_size.width <= 0 || reference_size.height <= 0) {
        throw std::invalid_argument("reference size must be positive");
    }
    if (coordinate_offset.x < 0 || coordinate_offset.y < 0 ||
        coordinate_offset.x + working_gray.cols > reference_size.width ||
        coordinate_offset.y + working_gray.rows > reference_size.height) {
        throw std::invalid_argument(
            "detector frame and offset must fit within the reference frame");
    }
    if (!std::isfinite(minimum_bbox_area) || minimum_bbox_area < 0.0 ||
        !std::isfinite(minimum_bbox_side) || minimum_bbox_side < 0.0) {
        throw std::invalid_argument("bbox prefilter thresholds must be finite");
    }

    const int kernel = gaussian_blur_size;
    if (kernel > 1 && (kernel % 2) == 1) {
        cv::GaussianBlur(working_gray,
                         working_gray,
                         cv::Size(kernel, kernel),
                         0.0);
    }

    cv::Mat local_edges;
    cv::Mat &edges = edge_buffer == nullptr ? local_edges : *edge_buffer;
    cv::Canny(working_gray,
              edges,
              config::kCannyThreshold1,
              config::kCannyThreshold2);

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(edges,
                     contours,
                     cv::RETR_EXTERNAL,
                     cv::CHAIN_APPROX_SIMPLE);

    const float minimum_contour_area =
        static_cast<float>(reference_size.width * reference_size.height) *
        config::kContourAreaMinRatio;
    const double approximation_ratio =
        static_cast<double>(config::kApproxEpsilon);
    const double maximum_allowed_cosine =
        static_cast<double>(config::kMaximumAngleCosine);
    const bool internal_left = coordinate_offset.x > 0;
    const bool internal_top = coordinate_offset.y > 0;
    const bool internal_right =
        coordinate_offset.x + working_gray.cols < reference_size.width;
    const bool internal_bottom =
        coordinate_offset.y + working_gray.rows < reference_size.height;
    const bool has_internal_boundary =
        internal_left || internal_top || internal_right || internal_bottom;
    const int boundary_guard =
        kernel > 1 && (kernel % 2) == 1 ? 2 : 1;
    const bool use_bbox_prefilter =
        minimum_bbox_area > 0.0 || minimum_bbox_side > 0.0;

    std::vector<Rectangle> rectangles;
    rectangles.reserve(contours.size());
    for (const std::vector<cv::Point> &contour : contours) {
        cv::Rect contour_box;
        if (use_bbox_prefilter || has_internal_boundary) {
            contour_box = cv::boundingRect(contour);
            if (has_internal_boundary &&
                ((internal_left && contour_box.x <= boundary_guard) ||
                 (internal_top && contour_box.y <= boundary_guard) ||
                 (internal_right &&
                  contour_box.x + contour_box.width >=
                      working_gray.cols - boundary_guard) ||
                 (internal_bottom &&
                  contour_box.y + contour_box.height >=
                      working_gray.rows - boundary_guard))) {
                continue;
            }
        }
        if (use_bbox_prefilter) {
            const double bbox_area =
                static_cast<double>(contour_box.width) * contour_box.height;
            if (bbox_area < minimum_bbox_area ||
                contour_box.width < minimum_bbox_side ||
                contour_box.height < minimum_bbox_side) {
                continue;
            }
        }

        const double contour_area = std::abs(cv::contourArea(contour));
        if (contour_area < static_cast<double>(minimum_contour_area)) {
            continue;
        }
        const double perimeter = cv::arcLength(contour, true);
        if (perimeter <= kGeometryEpsilon) {
            continue;
        }

        std::vector<cv::Point> approximation;
        cv::approxPolyDP(contour,
                         approximation,
                         approximation_ratio * perimeter,
                         true);
        if (approximation.size() != 4 ||
            !cv::isContourConvex(approximation)) {
            continue;
        }

        bool is_rectangle = true;
        for (std::size_t index = 0; index < approximation.size(); ++index) {
            const cv::Point &previous =
                approximation[(index + 1U) % approximation.size()];
            const cv::Point &vertex = approximation[index];
            const cv::Point &following =
                approximation[(index + 3U) % approximation.size()];
            if (std::abs(corner_cosine(previous, vertex, following)) >
                maximum_allowed_cosine) {
                is_rectangle = false;
                break;
            }
        }
        if (!is_rectangle) {
            continue;
        }

        const cv::Rect box = cv::boundingRect(approximation);
        Rectangle rectangle;
        rectangle.x = box.x + coordinate_offset.x;
        rectangle.y = box.y + coordinate_offset.y;
        rectangle.width = box.width;
        rectangle.height = box.height;
        for (std::size_t index = 0; index < rectangle.corners.size(); ++index) {
            rectangle.corners[index] =
                approximation[index] + coordinate_offset;
        }
        rectangles.push_back(rectangle);
    }
    return rectangles;
}

namespace {

std::vector<Rectangle> detect_small_rectangles_fallback(
    cv::Mat &working_gray,
    cv::Size reference_size,
    cv::Point coordinate_offset,
    cv::Mat &edge_buffer,
    double maximum_bounding_area,
    double minimum_fill_ratio,
    int canny_threshold1,
    int canny_threshold2,
    bool close_edges,
    bool require_quadrilateral)
{
    require_gray_u8(working_gray, "fallback detector frame");
    cv::Canny(working_gray,
              edge_buffer,
              canny_threshold1,
              canny_threshold2);
    if (close_edges) {
        static const cv::Mat close_kernel = cv::getStructuringElement(
            cv::MORPH_RECT,
            cv::Size(config::kFallbackMorphologyKernel,
                     config::kFallbackMorphologyKernel));
        cv::morphologyEx(edge_buffer,
                         edge_buffer,
                         cv::MORPH_CLOSE,
                         close_kernel);
    }

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(edge_buffer,
                     contours,
                     cv::RETR_EXTERNAL,
                     cv::CHAIN_APPROX_SIMPLE);

    const bool internal_left = coordinate_offset.x > 0;
    const bool internal_top = coordinate_offset.y > 0;
    const bool internal_right =
        coordinate_offset.x + working_gray.cols < reference_size.width;
    const bool internal_bottom =
        coordinate_offset.y + working_gray.rows < reference_size.height;
    const double scale_x = static_cast<double>(reference_size.width) /
                           config::kDetectionWidth;
    const double scale_y = static_cast<double>(reference_size.height) /
                           config::kDetectionHeight;
    const double linear_scale = std::min(scale_x, scale_y);
    const double area_scale = scale_x * scale_y;
    const int boundary_guard = std::max(1, round_to_int(linear_scale));
    std::vector<Rectangle> rectangles;
    rectangles.reserve(contours.size());
    for (const std::vector<cv::Point> &contour : contours) {
        const cv::Rect contour_box = cv::boundingRect(contour);
        if ((internal_left && contour_box.x <= boundary_guard) ||
            (internal_top && contour_box.y <= boundary_guard) ||
            (internal_right &&
             contour_box.x + contour_box.width >=
                 working_gray.cols - boundary_guard) ||
            (internal_bottom &&
             contour_box.y + contour_box.height >=
                 working_gray.rows - boundary_guard)) {
            continue;
        }
        const double bounding_area =
            static_cast<double>(contour_box.width) * contour_box.height;
        if (bounding_area > maximum_bounding_area * area_scale) {
            continue;
        }

        const double contour_area = std::abs(cv::contourArea(contour));
        if (require_quadrilateral) {
            const double perimeter = cv::arcLength(contour, true);
            if (perimeter <= kGeometryEpsilon) {
                continue;
            }
            std::vector<cv::Point> approximation;
            cv::approxPolyDP(contour,
                             approximation,
                             static_cast<double>(config::kApproxEpsilon) *
                                 perimeter,
                             true);
            if (approximation.size() != 4 ||
                !cv::isContourConvex(approximation)) {
                continue;
            }
            bool rectangular_angles = true;
            for (std::size_t index = 0;
                 index < approximation.size();
                 ++index) {
                const cv::Point &previous =
                    approximation[(index + 1U) % approximation.size()];
                const cv::Point &vertex = approximation[index];
                const cv::Point &following =
                    approximation[(index + 3U) % approximation.size()];
                if (std::abs(corner_cosine(previous, vertex, following)) >
                    static_cast<double>(config::kMaximumAngleCosine)) {
                    rectangular_angles = false;
                    break;
                }
            }
            if (!rectangular_angles) {
                continue;
            }
        }
        const cv::RotatedRect rotated = cv::minAreaRect(contour);
        const double short_side =
            std::min(rotated.size.width, rotated.size.height);
        const double long_side =
            std::max(rotated.size.width, rotated.size.height);
        const double rotated_area = short_side * long_side;
        if (rotated_area <
                config::kSmallFallbackMinimumRotatedArea * area_scale ||
            short_side < config::kSmallFallbackMinimumSide * linear_scale ||
            long_side <
                config::kSmallFallbackMinimumLongSide * linear_scale ||
            long_side / short_side > config::kSmallFallbackMaximumAspect ||
            contour_area / rotated_area < minimum_fill_ratio) {
            continue;
        }

        cv::Point2f rotated_points[4];
        rotated.points(rotated_points);
        bool corners_supported = true;
        const double maximum_corner_distance =
            config::kSmallFallbackMaximumCornerDistance * linear_scale;
        const double maximum_corner_distance_squared =
            maximum_corner_distance * maximum_corner_distance;
        for (const cv::Point2f &corner : rotated_points) {
            double minimum_distance_squared =
                std::numeric_limits<double>::infinity();
            for (const cv::Point &point : contour) {
                const double dx = corner.x - static_cast<float>(point.x);
                const double dy = corner.y - static_cast<float>(point.y);
                minimum_distance_squared = std::min(
                    minimum_distance_squared,
                    dx * dx + dy * dy);
                if (minimum_distance_squared <=
                    maximum_corner_distance_squared) {
                    break;
                }
            }
            if (minimum_distance_squared >
                maximum_corner_distance_squared) {
                corners_supported = false;
                break;
            }
        }
        if (!corners_supported) {
            continue;
        }
        std::vector<cv::Point> corners;
        corners.reserve(4);
        for (const cv::Point2f &point : rotated_points) {
            corners.emplace_back(round_to_int(point.x), round_to_int(point.y));
        }
        const cv::Rect box = cv::boundingRect(corners);
        Rectangle rectangle;
        rectangle.x = box.x + coordinate_offset.x;
        rectangle.y = box.y + coordinate_offset.y;
        rectangle.width = box.width;
        rectangle.height = box.height;
        for (std::size_t index = 0; index < rectangle.corners.size(); ++index) {
            rectangle.corners[index] = corners[index] + coordinate_offset;
        }
        rectangles.push_back(rectangle);
    }
    return rectangles;
}

} // namespace

// 第二层过滤不再查看原图，只根据几何量排除过小、过扁、占画面异常的候选。
// “绝对像素门限”保证角点足够清楚，“面积比例门限”让不同分辨率具有相近标准。
std::vector<FilteredRectangle> filter_rectangles(
    const std::vector<Rectangle> &rectangles,
    int image_width,
    int image_height,
    double minimum_area,
    double minimum_side,
    double minimum_area_ratio,
    double aspect_minimum,
    double aspect_maximum)
{
    if (image_width <= 0 || image_height <= 0) {
        throw std::invalid_argument("filter image dimensions must be positive");
    }
    const double total_pixels =
        static_cast<double>(image_width) * image_height;
    std::vector<FilteredRectangle> valid;
    valid.reserve(rectangles.size());
    for (const Rectangle &rectangle : rectangles) {
        const double width = rectangle.width;
        const double height = rectangle.height;
        const double area = width * height;
        if (area < minimum_area) {
            continue;
        }
        if (area < total_pixels * minimum_area_ratio) {
            continue;
        }
        const double shortest = std::min(width, height);
        const double aspect_ratio =
            shortest > 0.0 ? std::max(width, height) / shortest : 0.0;
        if (aspect_ratio < aspect_minimum || aspect_ratio > aspect_maximum) {
            continue;
        }
        if (width < minimum_side || height < minimum_side) {
            continue;
        }
        const RectangleGeometry geometry = rectangle_geometry(rectangle);
        valid.push_back(FilteredRectangle{rectangle, geometry.center, area});
    }
    return valid;
}

// 黑色胶带有内沿和外沿，Canny 会看到两个中心几乎相同的框。此函数把它们分组，
// 每组保留更能代表靶纸外框的候选，避免同一个物体被当成两个目标。
std::vector<FilteredRectangle> merge_concentric(
    const std::vector<FilteredRectangle> &rectangles,
    double center_merge_distance)
{
    std::vector<FilteredRectangle> merged;
    std::vector<bool> used(rectangles.size(), false);
    for (std::size_t i = 0; i < rectangles.size(); ++i) {
        if (used[i]) {
            continue;
        }
        FilteredRectangle best = rectangles[i];
        const cv::Point2d anchor = rectangles[i].center;
        for (std::size_t j = i + 1; j < rectangles.size(); ++j) {
            if (used[j]) {
                continue;
            }
            const double distance = cv::norm(anchor - rectangles[j].center);
            if (distance < center_merge_distance) {
                used[j] = true;
                if (rectangles[j].bounding_area > best.bounding_area) {
                    best = rectangles[j];
                }
            }
        }
        used[i] = true;
        merged.push_back(best);
    }
    return merged;
}

std::optional<Rectangle> select_best_rectangle(
    const std::vector<Rectangle> &rectangles)
{
    const std::vector<FilteredRectangle> merged =
        merge_concentric(filter_rectangles(rectangles));
    if (merged.empty()) {
        return std::nullopt;
    }
    const FilteredRectangle *best = &merged.front();
    for (const FilteredRectangle &candidate : merged) {
        if (candidate.bounding_area > best->bounding_area) {
            best = &candidate;
        }
    }
    return best->rectangle;
}

// 关联并非简单选“最大框”。先计算候选与预测框的 IoU、中心距离和面积倍率；
// 满足门限后再综合评分。这样旁边出现更大的矩形时，锁定目标也不容易瞬间跳走。
std::optional<Rectangle> select_associated_rectangle(
    const std::vector<Rectangle> &rectangles,
    const Rectangle &predicted_rectangle,
    double minimum_iou,
    double maximum_center_ratio)
{
    if (!predicted_rectangle.valid()) {
        return std::nullopt;
    }
    const std::vector<FilteredRectangle> merged =
        merge_concentric(filter_rectangles(rectangles));
    if (merged.empty()) {
        return std::nullopt;
    }

    const cv::Point2d predicted_center =
        rectangle_geometry(predicted_rectangle).center;
    const double predicted_area =
        std::max(1.0,
                 static_cast<double>(predicted_rectangle.width) *
                     predicted_rectangle.height);
    const double predicted_diagonal =
        std::max(1.0,
                 std::hypot(static_cast<double>(predicted_rectangle.width),
                            static_cast<double>(predicted_rectangle.height)));

    std::optional<Rectangle> best;
    double best_score = -std::numeric_limits<double>::infinity();
    for (const FilteredRectangle &candidate : merged) {
        const double area_ratio = candidate.bounding_area / predicted_area;
        if (area_ratio < config::kAssociationMinimumAreaRatio ||
            area_ratio > config::kAssociationMaximumAreaRatio) {
            continue;
        }
        const double iou =
            bounding_box_iou(candidate.rectangle, predicted_rectangle);
        const double normalized_distance =
            cv::norm(candidate.center - predicted_center) / predicted_diagonal;
        if (iou < minimum_iou &&
            normalized_distance > maximum_center_ratio) {
            continue;
        }
        const double score =
            2.0 * iou - normalized_distance -
            0.25 * std::abs(std::log(std::max(area_ratio, kGeometryEpsilon)));
        if (score > best_score) {
            best = candidate.rectangle;
            best_score = score;
        }
    }
    return best;
}

// ROI 是下一帧真正进行边缘检测的小矩形区域。它以目标为中心按 scale 扩张，
// 再加 minimum_margin 并裁到图像边界；center_offset 是速度预测产生的像素位移。
std::optional<cv::Rect> predict_rectangle_roi(const Rectangle &rectangle,
                                               cv::Size image_size,
                                               double scale,
                                               double minimum_margin,
                                               cv::Point2d center_offset)
{
    if (!rectangle.valid()) {
        throw std::invalid_argument("ROI rectangle dimensions must be positive");
    }
    if (image_size.width <= 0 || image_size.height <= 0) {
        throw std::invalid_argument("ROI image size must be positive");
    }
    if (!std::isfinite(scale) || scale < 1.0 ||
        !std::isfinite(minimum_margin) || minimum_margin < 0.0 ||
        !std::isfinite(center_offset.x) ||
        !std::isfinite(center_offset.y)) {
        throw std::invalid_argument("invalid ROI expansion parameters");
    }

    const double center_x = rectangle.x + rectangle.width * 0.5 +
                            center_offset.x;
    const double center_y = rectangle.y + rectangle.height * 0.5 +
                            center_offset.y;
    const double roi_width =
        std::max(rectangle.width * scale,
                 rectangle.width + 2.0 * minimum_margin);
    const double roi_height =
        std::max(rectangle.height * scale,
                 rectangle.height + 2.0 * minimum_margin);
    const auto clipped_floor = [](double value, int upper) {
        if (value <= 0.0) {
            return 0;
        }
        if (value >= upper) {
            return upper;
        }
        return static_cast<int>(std::floor(value));
    };
    const auto clipped_ceil = [](double value, int upper) {
        if (value <= 0.0) {
            return 0;
        }
        if (value >= upper) {
            return upper;
        }
        return static_cast<int>(std::ceil(value));
    };
    const int left = clipped_floor(center_x - roi_width * 0.5,
                                   image_size.width);
    const int top = clipped_floor(center_y - roi_height * 0.5,
                                  image_size.height);
    const int right = clipped_ceil(center_x + roi_width * 0.5,
                                   image_size.width);
    const int bottom = clipped_ceil(center_y + roi_height * 0.5,
                                    image_size.height);
    if (right <= left || bottom <= top) {
        return std::nullopt;
    }
    return cv::Rect(left, top, right - left, bottom - top);
}

Rectangle scale_rectangle(const Rectangle &rectangle,
                          double scale_x,
                          double scale_y)
{
    if (!rectangle.valid()) {
        throw std::invalid_argument("rectangle dimensions must be positive");
    }
    if (!std::isfinite(scale_x) || !std::isfinite(scale_y) ||
        scale_x <= 0.0 || scale_y <= 0.0) {
        throw std::invalid_argument("rectangle scales must be positive");
    }
    Rectangle scaled;
    scaled.x = round_to_int(rectangle.x * scale_x);
    scaled.y = round_to_int(rectangle.y * scale_y);
    const int right =
        round_to_int((rectangle.x + rectangle.width) * scale_x);
    const int bottom =
        round_to_int((rectangle.y + rectangle.height) * scale_y);
    scaled.width = std::max(1, right - scaled.x);
    scaled.height = std::max(1, bottom - scaled.y);
    for (std::size_t index = 0; index < rectangle.corners.size(); ++index) {
        scaled.corners[index].x =
            round_to_int(rectangle.corners[index].x * scale_x);
        scaled.corners[index].y =
            round_to_int(rectangle.corners[index].y * scale_y);
    }
    return scaled;
}

RectangleGeometry rectangle_geometry(const Rectangle &rectangle)
{
    RectangleGeometry geometry;
    const cv::Point2d p1(rectangle.corners[0].x, rectangle.corners[0].y);
    const cv::Point2d p2(rectangle.corners[1].x, rectangle.corners[1].y);
    const cv::Point2d p3(rectangle.corners[2].x, rectangle.corners[2].y);
    const cv::Point2d p4(rectangle.corners[3].x, rectangle.corners[3].y);
    geometry.center = line_intersection(p1, p3, p2, p4);
    geometry.diagonal_13 = cv::norm(p1 - p3);
    geometry.diagonal_24 = cv::norm(p2 - p4);
    return geometry;
}

double rectangle_polygon_area(const Rectangle &rectangle)
{
    if (!rectangle.valid()) {
        return 0.0;
    }
    double cross_sum = 0.0;
    for (std::size_t index = 0; index < rectangle.corners.size(); ++index) {
        const cv::Point &point = rectangle.corners[index];
        const cv::Point &next =
            rectangle.corners[(index + 1U) % rectangle.corners.size()];
        cross_sum += static_cast<double>(point.x) * next.y -
                     static_cast<double>(next.x) * point.y;
    }
    return std::abs(cross_sum) * 0.5;
}

Observation rectangle_observation(const Rectangle &rectangle)
{
    Observation observation;
    observation.center = rectangle_geometry(rectangle).center;
    observation.polygon_area = rectangle_polygon_area(rectangle);
    observation.valid = rectangle.valid() && observation.polygon_area > 0.0;
    return observation;
}

cv::Point2d draw_rectangle_overlay(cv::Mat &frame,
                                   const Rectangle &rectangle,
                                   bool *ok,
                                   double circle_radius_ratio,
                                   int circle_segments,
                                   int thickness,
                                   DrawColorOrder color_order)
{
    if (ok != nullptr) {
        *ok = false;
    }
    require_drawable_u8(frame);
    if (!rectangle.valid()) {
        return cv::Point2d();
    }
    const RectangleGeometry geometry = rectangle_geometry(rectangle);
    const cv::Scalar overlay =
        draw_color(frame, config::kOverlayColorBgr, color_order);
    const cv::Scalar diagonal =
        draw_color(frame, config::kDiagonalColorBgr, color_order);
    const int draw_thickness = std::max(1, thickness);
    const int line_type =
        config::kDisplayAntialias ? cv::LINE_AA : cv::LINE_8;

    for (std::size_t index = 0; index < rectangle.corners.size(); ++index) {
        cv::line(frame,
                 rectangle.corners[index],
                 rectangle.corners[(index + 1U) % rectangle.corners.size()],
                 overlay,
                 draw_thickness,
                 line_type);
    }
    cv::line(frame,
             rectangle.corners[0],
             rectangle.corners[2],
             diagonal,
             draw_thickness,
             line_type);
    cv::line(frame,
             rectangle.corners[1],
             rectangle.corners[3],
             diagonal,
             draw_thickness,
             line_type);

    const int segments = std::max(3, circle_segments);
    if (geometry.diagonal_13 > kGeometryEpsilon &&
        geometry.diagonal_24 > kGeometryEpsilon) {
        const double average_diagonal =
            (geometry.diagonal_13 + geometry.diagonal_24) * 0.5;
        const double radius_value = average_diagonal * circle_radius_ratio;
        cv::Point2d start = perspective_circle_point(
            0.0,
            radius_value,
            geometry.center,
            geometry.diagonal_13,
            geometry.diagonal_24,
            rectangle.corners);
        for (int index = 0; index < segments; ++index) {
            const double angle =
                2.0 * kPi * static_cast<double>(index + 1) / segments;
            const cv::Point2d end = perspective_circle_point(
                angle,
                radius_value,
                geometry.center,
                geometry.diagonal_13,
                geometry.diagonal_24,
                rectangle.corners);
            cv::line(frame,
                     cv::Point(static_cast<int>(start.x),
                               static_cast<int>(start.y)),
                     cv::Point(static_cast<int>(end.x),
                               static_cast<int>(end.y)),
                     overlay,
                     draw_thickness,
                     line_type);
            start = end;
        }
    }
    cv::circle(frame,
               cv::Point(static_cast<int>(geometry.center.x),
                         static_cast<int>(geometry.center.y)),
               4,
               overlay,
               cv::FILLED,
               line_type);
    if (ok != nullptr) {
        *ok = true;
    }
    return geometry.center;
}

void draw_text_overlays(cv::Mat &frame,
                        double fps,
                         const Rectangle *rectangle,
                         bool show_fps,
                         bool show_target_text,
                         VisualStatus status,
                         DrawColorOrder color_order)
{
    require_drawable_u8(frame);
    const cv::Scalar fps_color =
        draw_color(frame, config::kFpsColorBgr, color_order);
    const cv::Scalar outline =
        draw_color(frame, config::kTextOutlineColorBgr, color_order);
    constexpr int font = cv::FONT_HERSHEY_SIMPLEX;
    constexpr double scale = 0.7;
    const int line_type =
        config::kDisplayAntialias ? cv::LINE_AA : cv::LINE_8;

    if (show_fps) {
        char text[32]{};
        std::snprintf(text, sizeof(text), "FPS: %.1f", fps);
        cv::putText(frame,
                    text,
                    cv::Point(5, 24),
                    font,
                    scale,
                    outline,
                    4,
                    line_type);
        cv::putText(frame,
                    text,
                    cv::Point(5, 24),
                    font,
                    scale,
                    fps_color,
                    2,
                    line_type);
    }
    if (show_target_text) {
        const VisualStatus display_status = rectangle != nullptr
            ? status
            : VisualStatus::kLost;
        const std::array<int, 3> &status_color =
            display_status == VisualStatus::kOk
                ? config::kOverlayColorBgr
                : (display_status == VisualStatus::kHold
                       ? config::kDiagonalColorBgr
                       : config::kLostColorBgr);
        const cv::Scalar target_color =
            draw_color(frame, status_color, color_order);
        char text[32]{};
        std::snprintf(text,
                      sizeof(text),
                      "Target: %s",
                      visual_status_name(display_status));
        const cv::Point origin(5, std::max(24, frame.rows - 6));
        cv::putText(frame,
                    text,
                    origin,
                    font,
                    scale,
                    outline,
                    4,
                    line_type);
        cv::putText(frame,
                    text,
                    origin,
                    font,
                    scale,
                    target_color,
                    2,
                    line_type);
    }
}

TemporalRectangleHold::TemporalRectangleHold(std::uint32_t hold_ms)
    : hold_ms_(hold_ms)
{
}

TemporalResult TemporalRectangleHold::update(
    const std::optional<Rectangle> &measurement,
    std::uint64_t now_ms)
{
    if (measurement.has_value()) {
        last_rectangle_ = measurement;
        last_measurement_ms_ = now_ms;
        have_measurement_time_ = true;
        return TemporalResult{measurement, VisualStatus::kOk};
    }
    if (hold_ms_ > 0 && last_rectangle_.has_value() &&
        have_measurement_time_ &&
        elapsed_tick_ms(now_ms, last_measurement_ms_) <= hold_ms_) {
        return TemporalResult{last_rectangle_, VisualStatus::kHold};
    }
    last_rectangle_.reset();
    have_measurement_time_ = false;
    return TemporalResult{std::nullopt, VisualStatus::kLost};
}

void TemporalRectangleHold::reset()
{
    last_measurement_ms_ = 0;
    have_measurement_time_ = false;
    last_rectangle_.reset();
}

VisionProcessor::VisionProcessor()
{
    global_frame_.create(config::kGlobalDetectionHeight,
                         config::kGlobalDetectionWidth,
                         CV_8UC1);
    global_edge_buffer_.create(config::kGlobalDetectionHeight,
                               config::kGlobalDetectionWidth,
                               CV_8UC1);
    capture_global_frame_.create(config::kImageHeight,
                                 config::kImageWidth,
                                 CV_8UC1);
    capture_global_edge_buffer_.create(config::kImageHeight,
                                       config::kImageWidth,
                                       CV_8UC1);
}

std::vector<Rectangle> VisionProcessor::detect_full(
    const cv::Mat &detection_gray)
{
    detection_gray.copyTo(global_frame_);
    return detect_rectangles(
        global_frame_,
        cv::Size(config::kGlobalDetectionWidth,
                  config::kGlobalDetectionHeight),
        cv::Point(),
        config::kGlobalMinimumArea,
        config::kGlobalMinimumSide,
        &global_edge_buffer_,
        config::kGlobalGaussianBlurSize);
}

std::vector<Rectangle> VisionProcessor::detect_roi_exact(
    const cv::Mat &detection_gray,
    const cv::Rect &roi)
{
    detection_gray(roi).copyTo(roi_frame_);
    return detect_rectangles(roi_frame_,
                             cv::Size(config::kDetectionWidth,
                                      config::kDetectionHeight),
                             roi.tl(),
                             config::kMinimumArea,
                             config::kMinimumSide,
                             &roi_edge_buffer_);
}

// 弱边恢复只在预测 ROI 内运行：较低 Canny 阈值找回灰暗边缘，3x3 闭运算连接
// 断裂的小线段，再以 minAreaRect 拟合。它比严格路径宽松，因此不能用于全图常开。
std::vector<Rectangle> VisionProcessor::detect_roi_fallback(
    const cv::Mat &detection_gray,
    const cv::Rect &roi)
{
    detection_gray(roi).copyTo(roi_frame_);
    return detect_small_rectangles_fallback(
        roi_frame_,
        cv::Size(config::kDetectionWidth, config::kDetectionHeight),
        roi.tl(),
        roi_edge_buffer_,
        config::kSmallFallbackMaximumBoundingArea,
        config::kSmallFallbackMinimumFillRatio,
        config::kCannyThreshold1,
        config::kCannyThreshold2,
        false,
        false);
}

std::vector<Rectangle> VisionProcessor::detect_capture_full_fallback(
    const cv::Mat &capture_gray)
{
    capture_gray.copyTo(capture_global_frame_);
    return detect_small_rectangles_fallback(
        capture_global_frame_,
        cv::Size(config::kImageWidth, config::kImageHeight),
        cv::Point(),
        capture_global_edge_buffer_,
        config::kNativeRecoveryMaximumBoundingAreaAtDetectionScale,
        config::kNativeRecoveryMinimumFillRatio,
        config::kFallbackCannyThreshold1,
        config::kFallbackCannyThreshold2,
        true,
        true);
}

std::vector<Rectangle> VisionProcessor::detect_capture_roi_exact(
    const cv::Mat &capture_gray,
    const cv::Rect &roi)
{
    capture_gray(roi).copyTo(capture_roi_frame_);
    const double scale_x = static_cast<double>(config::kImageWidth) /
                           config::kDetectionWidth;
    const double scale_y = static_cast<double>(config::kImageHeight) /
                           config::kDetectionHeight;
    return detect_rectangles(
        capture_roi_frame_,
        cv::Size(config::kImageWidth, config::kImageHeight),
        roi.tl(),
        config::kMinimumArea * scale_x * scale_y,
        config::kMinimumSide * std::min(scale_x, scale_y),
        &capture_roi_edge_buffer_);
}

std::vector<Rectangle> VisionProcessor::detect_capture_roi_fallback(
    const cv::Mat &capture_gray,
    const cv::Rect &roi)
{
    capture_gray(roi).copyTo(capture_roi_frame_);
    return detect_small_rectangles_fallback(
        capture_roi_frame_,
        cv::Size(config::kImageWidth, config::kImageHeight),
        roi.tl(),
        capture_roi_edge_buffer_,
        config::kSmallFallbackMaximumBoundingArea,
        config::kSmallFallbackMinimumFillRatio,
        config::kFallbackCannyThreshold1,
        config::kFallbackCannyThreshold2,
        true,
        false);
}

std::optional<Rectangle> VisionProcessor::select_best(
    const std::vector<Rectangle> &rectangles) const
{
    return select_best_rectangle(rectangles);
}

std::optional<Rectangle> VisionProcessor::select_associated(
    const std::vector<Rectangle> &rectangles,
    const Rectangle &predicted,
    double maximum_center_ratio) const
{
    return select_associated_rectangle(rectangles,
                                       predicted,
                                       config::kAssociationMinimumIou,
                                       maximum_center_ratio);
}

// 第一次候选写入 pending，下一帧若仍能关联才真正返回。超过最大间隔或位置/面积
// 不一致就重新计数。这一帧延迟换来对反光、噪点和偶然四边形的显著抑制。
std::optional<Rectangle> VisionProcessor::confirm_acquisition(
    const std::optional<Rectangle> &candidate,
    std::uint64_t now_ms)
{
    if (!candidate.has_value()) {
        if (pending_acquisition_.has_value() &&
            elapsed_tick_ms(now_ms, pending_acquisition_ms_) >
                static_cast<std::uint32_t>(
                    config::kAcquisitionConfirmMaximumGapMs)) {
            pending_acquisition_.reset();
            pending_acquisition_count_ = 0;
        }
        return std::nullopt;
    }
    if (config::kAcquisitionConfirmFrames <= 1) {
        return candidate;
    }

    const bool within_gap = pending_acquisition_.has_value() &&
        elapsed_tick_ms(now_ms, pending_acquisition_ms_) <=
            static_cast<std::uint32_t>(
                config::kAcquisitionConfirmMaximumGapMs);
    const bool associated = within_gap &&
        select_associated_rectangle(
            {*candidate},
            *pending_acquisition_,
            config::kAssociationMinimumIou,
            config::kGlobalRecoveryMaximumCenterRatio)
            .has_value();
    pending_acquisition_count_ = associated
        ? pending_acquisition_count_ + 1
        : 1;
    pending_acquisition_ = candidate;
    pending_acquisition_ms_ = now_ms;
    if (pending_acquisition_count_ < config::kAcquisitionConfirmFrames) {
        return std::nullopt;
    }
    pending_acquisition_.reset();
    pending_acquisition_count_ = 0;
    return candidate;
}

std::optional<Rectangle> VisionProcessor::confirm_high_resolution_acquisition(
    const std::optional<Rectangle> &candidate,
    std::uint64_t now_ms)
{
    if (!candidate.has_value()) {
        pending_high_resolution_acquisition_.reset();
        pending_high_resolution_acquisition_count_ = 0;
        return std::nullopt;
    }
    if (config::kAcquisitionConfirmFrames <= 1) {
        return candidate;
    }

    const bool within_gap =
        pending_high_resolution_acquisition_.has_value() &&
        elapsed_tick_ms(now_ms, pending_high_resolution_acquisition_ms_) <=
            static_cast<std::uint32_t>(
                config::kHighResolutionRecoveryConfirmMaximumGapMs);
    const bool associated = within_gap &&
        select_associated_rectangle(
            {*candidate},
            *pending_high_resolution_acquisition_,
            config::kAssociationMinimumIou,
            config::kGlobalRecoveryMaximumCenterRatio)
            .has_value();
    pending_high_resolution_acquisition_count_ = associated
        ? pending_high_resolution_acquisition_count_ + 1
        : 1;
    pending_high_resolution_acquisition_ = candidate;
    pending_high_resolution_acquisition_ms_ = now_ms;
    if (pending_high_resolution_acquisition_count_ <
        config::kAcquisitionConfirmFrames) {
        return std::nullopt;
    }
    pending_high_resolution_acquisition_.reset();
    pending_high_resolution_acquisition_count_ = 0;
    native_confirmation_retry_due_ = false;
    return candidate;
}

Rectangle VisionProcessor::predict_from_last(std::uint64_t now_ms) const
{
    if (!last_lock_rectangle_.has_value()) {
        throw std::logic_error("cannot predict without a locked rectangle");
    }
    const std::uint32_t elapsed_unclamped =
        have_last_lock_time_ ? elapsed_tick_ms(now_ms, last_lock_ms_) : 0U;
    const std::uint32_t elapsed = std::min(
        elapsed_unclamped,
        static_cast<std::uint32_t>(config::kRoiPredictionMaximumAgeMs));
    const double prediction_x = std::max(
        -config::kRoiMaximumPredictionX,
        std::min(config::kRoiMaximumPredictionX,
                 measured_velocity_.x * static_cast<double>(elapsed)));
    const double prediction_y = std::max(
        -config::kRoiMaximumPredictionY,
        std::min(config::kRoiMaximumPredictionY,
                 measured_velocity_.y * static_cast<double>(elapsed)));
    return translated_rectangle(*last_lock_rectangle_,
                                prediction_x,
                                prediction_y);
}

// 接受真实测量时更新中心速度。速度采用 EMA，既能跟随移动，又避免一帧角点抖动
// 把下一帧 ROI 预测到错误位置。只有此函数能刷新“最后真实测量时间”。
void VisionProcessor::accept_measurement(const Rectangle &rectangle,
                                          std::uint64_t now_ms)
{
    pending_acquisition_.reset();
    pending_acquisition_count_ = 0;
    pending_high_resolution_acquisition_.reset();
    pending_high_resolution_acquisition_count_ = 0;
    native_confirmation_retry_due_ = false;
    native_stale_recovery_attempted_ = false;
    const cv::Point2d center = rectangle_geometry(rectangle).center;
    const std::uint32_t elapsed_ms =
        have_last_measured_time_
            ? elapsed_tick_ms(now_ms, last_measured_ms_)
            : 0U;
    if (last_measured_center_.has_value() && elapsed_ms > 0U) {
        const double elapsed = static_cast<double>(elapsed_ms);
        const cv::Point2d raw_velocity =
            (center - *last_measured_center_) * (1.0 / elapsed);
        measured_velocity_ =
            raw_velocity * config::kRoiVelocityAlpha +
            measured_velocity_ * (1.0 - config::kRoiVelocityAlpha);
    }
    last_measured_center_ = center;
    last_measured_ms_ = now_ms;
    have_last_measured_time_ = true;
    last_lock_rectangle_ = rectangle;
    last_lock_ms_ = now_ms;
    have_last_lock_time_ = true;
}

void VisionProcessor::clear_lock_state()
{
    pending_high_resolution_acquisition_.reset();
    pending_high_resolution_acquisition_ms_ = 0;
    pending_high_resolution_acquisition_count_ = 0;
    native_confirmation_retry_due_ = false;
    native_stale_recovery_attempted_ = false;
    last_lock_rectangle_.reset();
    last_measured_center_.reset();
    last_lock_ms_ = 0;
    last_measured_ms_ = 0;
    have_last_lock_time_ = false;
    have_last_measured_time_ = false;
    measured_velocity_ = cv::Point2d();
}

VisionResult VisionProcessor::process(const cv::Mat &detection_gray,
                                      std::uint64_t now_ms)
{
    return process_impl(detection_gray, nullptr, now_ms);
}

VisionResult VisionProcessor::process(const cv::Mat &detection_gray,
                                      const cv::Mat &capture_gray,
                                      std::uint64_t now_ms)
{
    return process_impl(detection_gray, &capture_gray, now_ms);
}

// 每帧总调度。阅读时抓住两个状态：have lock（已有可信目标）和 no lock。
// 有锁时优先使用便宜且抗干扰的预测 ROI；失败后按受控预算逐级恢复。无锁时低清
// 全局每帧运行，高分辨率全局每 8 帧补查一次。任何候选都要经过关联/两帧确认，
// 任何漏检都由 TemporalRectangleHold 决定 OK/HOLD/LOST，绝不直接沿用旧框冒充测量。
VisionResult VisionProcessor::process_impl(const cv::Mat &detection_gray,
                                           const cv::Mat *capture_gray,
                                           std::uint64_t now_ms)
{
    require_gray_u8(detection_gray, "vision input");
    if (detection_gray.cols != config::kDetectionWidth ||
        detection_gray.rows != config::kDetectionHeight) {
        throw std::invalid_argument("vision input must be 160x96");
    }
    if (capture_gray != nullptr) {
        require_gray_u8(*capture_gray, "capture input");
        if (capture_gray->cols != config::kImageWidth ||
            capture_gray->rows != config::kImageHeight) {
            throw std::invalid_argument("capture input must be 320x192");
        }
    }

    const double capture_scale_x =
        static_cast<double>(config::kImageWidth) / config::kDetectionWidth;
    const double capture_scale_y =
        static_cast<double>(config::kImageHeight) / config::kDetectionHeight;
    const double capture_linear_scale =
        std::min(capture_scale_x, capture_scale_y);

    if (capture_gray != nullptr && last_lock_rectangle_.has_value() &&
        (!have_last_lock_time_ ||
         elapsed_tick_ms(now_ms, last_lock_ms_) >
             static_cast<std::uint32_t>(
                 config::kVisionReacquireAnchorMs))) {
        clear_lock_state();
    }

    VisionResult result;
    std::optional<Rectangle> detected;
    std::optional<Rectangle> capture_detected;
    const bool native_recovery_periodic_due =
        capture_gray != nullptr &&
        config::kHighResolutionRecoveryEveryFrames > 0 &&
        frame_sequence_ % static_cast<std::uint64_t>(
            config::kHighResolutionRecoveryEveryFrames) == 0U;
    const bool native_confirmation_retry = native_confirmation_retry_due_;
    const bool native_recovery_due = capture_gray != nullptr &&
        (native_recovery_periodic_due ||
         native_confirmation_retry);
    const bool had_lock = last_lock_rectangle_.has_value();
    if (had_lock) {
        const Rectangle predicted = predict_from_last(now_ms);
        const std::uint32_t anchor_age_ms = have_last_lock_time_
            ? elapsed_tick_ms(now_ms, last_lock_ms_)
            : 0U;
        bool attempted_capture_roi = false;
        if (capture_gray != nullptr) {
            const Rectangle capture_predicted = scale_rectangle(
                predicted, capture_scale_x, capture_scale_y);
            const std::optional<cv::Rect> roi = predict_rectangle_roi(
                capture_predicted,
                cv::Size(config::kImageWidth, config::kImageHeight),
                config::kRoiSearchScale,
                config::kRoiMinimumMargin * capture_linear_scale);
            if (roi.has_value() && roi->area() <=
                    config::kHighResolutionRoiMaximumPixels) {
                attempted_capture_roi = true;
                result.roi_attempted = true;
                capture_detected = select_associated(
                    detect_capture_roi_exact(*capture_gray, *roi),
                    capture_predicted,
                    config::kAssociationMaximumCenterRatio);
                result.roi_exact_used = capture_detected.has_value();
                if (!capture_detected.has_value()) {
                    result.roi_fallback_attempted = true;
                    capture_detected = select_associated(
                        detect_capture_roi_fallback(*capture_gray, *roi),
                        capture_predicted,
                        config::kAssociationMaximumCenterRatio);
                    result.roi_fallback_used = capture_detected.has_value();
                }
                if (capture_detected.has_value()) {
                    detected = scale_rectangle(*capture_detected,
                                               1.0 / capture_scale_x,
                                               1.0 / capture_scale_y);
                }
            }
        }
        if (!attempted_capture_roi) {
            const std::optional<cv::Rect> roi =
                predict_rectangle_roi(predicted);
            if (roi.has_value()) {
                result.roi_attempted = true;
                detected = select_associated(
                    detect_roi_exact(detection_gray, *roi),
                    predicted,
                    config::kAssociationMaximumCenterRatio);
                result.roi_exact_used = detected.has_value();
                if (!detected.has_value()) {
                    result.roi_fallback_attempted = true;
                    detected = select_associated(
                        detect_roi_fallback(detection_gray, *roi),
                        predicted,
                        config::kAssociationMaximumCenterRatio);
                    result.roi_fallback_used = detected.has_value();
                }
            }
        }
        const bool stale_lock_age_due = have_last_lock_time_ &&
            anchor_age_ms >= static_cast<std::uint32_t>(
                config::kNativeRecoveryAfterMissMs);
        const bool native_recovery_for_stale_lock =
            !detected.has_value() && capture_gray != nullptr &&
            stale_lock_age_due &&
            (native_recovery_due || !native_stale_recovery_attempted_);
        bool native_retry_failed = false;
        if (native_recovery_for_stale_lock) {
            native_stale_recovery_attempted_ = true;
            native_confirmation_retry_due_ = false;
            result.global_attempted = true;
            result.native_global_attempted = true;
            const std::vector<Rectangle> native_rectangles =
                detect_capture_full_fallback(*capture_gray);
            const Rectangle capture_predicted = scale_rectangle(
                predicted, capture_scale_x, capture_scale_y);
            std::optional<Rectangle> native_candidate = select_associated(
                native_rectangles,
                capture_predicted,
                config::kNativeRecoveryMaximumCenterRatio);
            if (!native_candidate.has_value()) {
                native_candidate = select_best(native_rectangles);
            }
            result.native_global_candidate = native_candidate.has_value();
            capture_detected = confirm_high_resolution_acquisition(
                native_candidate, now_ms);
            if (!capture_detected.has_value()) {
                if (native_confirmation_retry) {
                    pending_high_resolution_acquisition_.reset();
                    pending_high_resolution_acquisition_count_ = 0;
                    native_retry_failed = true;
                } else if (native_candidate.has_value()) {
                    native_confirmation_retry_due_ = true;
                }
            }
            if (capture_detected.has_value()) {
                detected = scale_rectangle(*capture_detected,
                                           1.0 / capture_scale_x,
                                           1.0 / capture_scale_y);
                result.native_global_used = true;
            }
            result.recovered = detected.has_value();
        }
        if (!detected.has_value() &&
            (!native_recovery_for_stale_lock || native_retry_failed ||
             !result.native_global_candidate) &&
            config::kGlobalRecoveryOnFirstMiss) {
            result.global_attempted = true;
            result.low_global_attempted = true;
            const std::vector<Rectangle> low_rectangles =
                detect_full(detection_gray);
            result.low_global_candidate = !low_rectangles.empty();
            detected = select_associated(
                low_rectangles,
                predicted,
                config::kGlobalRecoveryMaximumCenterRatio);
            result.low_global_used = detected.has_value();
            result.recovered = detected.has_value();
        }
    } else {
        result.global_attempted = true;
        result.low_global_attempted = true;
        const std::optional<Rectangle> global_candidate =
            select_best(detect_full(detection_gray));
        result.low_global_candidate = global_candidate.has_value();
        detected = confirm_acquisition(global_candidate, now_ms);
        result.low_global_used = detected.has_value();
        if (!detected.has_value() && !global_candidate.has_value() &&
            capture_gray != nullptr && pending_acquisition_.has_value()) {
            const Rectangle capture_pending = scale_rectangle(
                *pending_acquisition_, capture_scale_x, capture_scale_y);
            const std::optional<cv::Rect> pending_roi = predict_rectangle_roi(
                capture_pending,
                cv::Size(config::kImageWidth, config::kImageHeight),
                config::kRoiSearchScale,
                config::kRoiMinimumMargin * capture_linear_scale);
            if (pending_roi.has_value() && pending_roi->area() <=
                    config::kHighResolutionRoiMaximumPixels) {
                result.roi_attempted = true;
                std::optional<Rectangle> high_resolution_candidate =
                    select_associated(
                        detect_capture_roi_exact(*capture_gray, *pending_roi),
                        capture_pending,
                        config::kAssociationMaximumCenterRatio);
                const bool exact_candidate =
                    high_resolution_candidate.has_value();
                bool fallback_candidate = false;
                if (!high_resolution_candidate.has_value()) {
                    result.roi_fallback_attempted = true;
                    high_resolution_candidate = select_associated(
                        detect_capture_roi_fallback(*capture_gray, *pending_roi),
                        capture_pending,
                        config::kAssociationMaximumCenterRatio);
                    fallback_candidate =
                        high_resolution_candidate.has_value();
                }
                if (high_resolution_candidate.has_value()) {
                    const Rectangle detector_candidate = scale_rectangle(
                        *high_resolution_candidate,
                        1.0 / capture_scale_x,
                        1.0 / capture_scale_y);
                    detected = confirm_acquisition(detector_candidate, now_ms);
                    if (detected.has_value()) {
                        capture_detected = high_resolution_candidate;
                        result.roi_exact_used = exact_candidate;
                        result.roi_fallback_used = fallback_candidate;
                        result.recovered = true;
                    }
                }
            }
        }
        if (!detected.has_value() && native_recovery_due) {
            native_confirmation_retry_due_ = false;
            result.native_global_attempted = true;
            const std::optional<Rectangle> high_resolution_candidate =
                select_best(detect_capture_full_fallback(*capture_gray));
            result.native_global_candidate =
                high_resolution_candidate.has_value();
            capture_detected = confirm_high_resolution_acquisition(
                high_resolution_candidate, now_ms);
            if (!capture_detected.has_value()) {
                if (native_confirmation_retry) {
                    pending_high_resolution_acquisition_.reset();
                    pending_high_resolution_acquisition_count_ = 0;
                } else if (high_resolution_candidate.has_value()) {
                    native_confirmation_retry_due_ = true;
                }
            }
            if (capture_detected.has_value()) {
                detected = scale_rectangle(*capture_detected,
                                           1.0 / capture_scale_x,
                                           1.0 / capture_scale_y);
                result.native_global_used = true;
                result.recovered = true;
            }
        }
    }

    std::optional<Rectangle> capture_measurement;
    if (detected.has_value()) {
        accept_measurement(*detected, now_ms);
        capture_measurement = capture_detected.has_value()
            ? capture_detected
            : std::optional<Rectangle>(scale_rectangle(*detected,
                                                       capture_scale_x,
                                                       capture_scale_y));
        result.has_measurement = true;
        result.measurement = *capture_measurement;
    }

    const TemporalResult temporal = temporal_.update(capture_measurement, now_ms);
    result.status = temporal.status;
    if (temporal.rectangle.has_value()) {
        result.has_display = true;
        result.display = *temporal.rectangle;
    }
    if (result.status == VisualStatus::kLost &&
        capture_gray == nullptr) {
        clear_lock_state();
    }
    ++frame_sequence_;
    return result;
}

void VisionProcessor::reset()
{
    temporal_.reset();
    clear_lock_state();
    pending_acquisition_.reset();
    pending_acquisition_ms_ = 0;
    pending_acquisition_count_ = 0;
    pending_high_resolution_acquisition_.reset();
    pending_high_resolution_acquisition_ms_ = 0;
    pending_high_resolution_acquisition_count_ = 0;
    native_confirmation_retry_due_ = false;
    native_stale_recovery_attempted_ = false;
    frame_sequence_ = 0;
}

} // namespace rectcam
