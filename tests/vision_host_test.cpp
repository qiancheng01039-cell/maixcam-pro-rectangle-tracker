#include <algorithm>

// 视觉主机回归使用程序生成的灰度图，不依赖现场光照。它覆盖普通框、远距小框、
// 弱边、移动、干扰物、HOLD/LOST 和显示颜色。测试的目的不是证明比赛现场必然命中，
// 而是保证优化召回率时不会破坏已验证的关联、误检抑制和时序边界。
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include <opencv2/imgproc.hpp>

#include "vision.hpp"

namespace {

int failures = 0;

void check(bool condition, const std::string &message)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

bool near(double first, double second, double tolerance = 1.0e-9)
{
    return std::abs(first - second) <= tolerance;
}

rectcam::Rectangle make_rectangle(int x, int y, int width, int height)
{
    rectcam::Rectangle rectangle;
    rectangle.x = x;
    rectangle.y = y;
    rectangle.width = width;
    rectangle.height = height;
    rectangle.corners = {{
        cv::Point(x, y),
        cv::Point(x + width - 1, y),
        cv::Point(x + width - 1, y + height - 1),
        cv::Point(x, y + height - 1),
    }};
    return rectangle;
}

cv::Mat make_target_frame(int x, int y, int width = 42, int height = 26)
{
    cv::Mat frame = cv::Mat::zeros(
        rectcam::config::kDetectionHeight,
        rectcam::config::kDetectionWidth,
        CV_8UC1);
    cv::rectangle(frame,
                  cv::Point(x, y),
                  cv::Point(x + width - 1, y + height - 1),
                  cv::Scalar(255),
                  3,
                  cv::LINE_8);
    return frame;
}

cv::Mat make_distant_target_frame(int x,
                                  int y,
                                  int width,
                                  int height,
                                  int border_value,
                                  double blur_sigma = 0.0,
                                  int noise_amplitude = 0,
                                  std::uint64_t seed = 0xFC26U)
{
    cv::Mat frame(rectcam::config::kDetectionHeight,
                  rectcam::config::kDetectionWidth,
                  CV_8UC1,
                  cv::Scalar(72));
    cv::rectangle(frame,
                  cv::Point(x, y),
                  cv::Point(x + width - 1, y + height - 1),
                  cv::Scalar(border_value),
                  1,
                  cv::LINE_8);
    if (blur_sigma > 0.0) {
        cv::GaussianBlur(frame,
                         frame,
                         cv::Size(3, 3),
                         blur_sigma,
                         blur_sigma);
    }
    if (noise_amplitude > 0) {
        cv::Mat signed_frame;
        frame.convertTo(signed_frame, CV_16SC1);
        cv::Mat noise(frame.size(), CV_16SC1);
        cv::RNG random(seed);
        random.fill(noise,
                    cv::RNG::UNIFORM,
                    -noise_amplitude,
                    noise_amplitude + 1);
        signed_frame += noise;
        signed_frame.convertTo(frame, CV_8UC1);
    }
    return frame;
}

cv::Mat make_capture_target_frame(int x,
                                  int y,
                                  int width,
                                  int height,
                                  int border_value = 252)
{
    cv::Mat frame(rectcam::config::kImageHeight,
                  rectcam::config::kImageWidth,
                  CV_8UC1,
                  cv::Scalar(72));
    cv::rectangle(frame,
                  cv::Point(x, y),
                  cv::Point(x + width - 1, y + height - 1),
                  cv::Scalar(border_value),
                  2,
                  cv::LINE_8);
    return frame;
}

cv::Mat make_native_distant_target_frame(
    int x,
    int y,
    int width,
    int height,
    int border_value = 132,
    bool broken_edges = false,
    int noise_amplitude = 0,
    std::uint64_t seed = 0xD157U)
{
    cv::Mat frame(rectcam::config::kImageHeight,
                  rectcam::config::kImageWidth,
                  CV_8UC1,
                  cv::Scalar(72));
    cv::rectangle(frame,
                  cv::Point(x, y),
                  cv::Point(x + width - 1, y + height - 1),
                  cv::Scalar(border_value),
                  1,
                  cv::LINE_8);
    if (broken_edges) {
        const int center_x = x + width / 2;
        const int center_y = y + height / 2;
        cv::line(frame,
                 cv::Point(center_x, y),
                 cv::Point(center_x + 1, y),
                 cv::Scalar(72),
                 1,
                 cv::LINE_8);
        cv::line(frame,
                 cv::Point(center_x, y + height - 1),
                 cv::Point(center_x + 1, y + height - 1),
                 cv::Scalar(72),
                 1,
                 cv::LINE_8);
        cv::line(frame,
                 cv::Point(x, center_y),
                 cv::Point(x, center_y + 1),
                 cv::Scalar(72),
                 1,
                 cv::LINE_8);
        cv::line(frame,
                 cv::Point(x + width - 1, center_y),
                 cv::Point(x + width - 1, center_y + 1),
                 cv::Scalar(72),
                 1,
                 cv::LINE_8);
    }
    cv::GaussianBlur(frame, frame, cv::Size(3, 3), 0.65, 0.65);
    if (noise_amplitude > 0) {
        cv::Mat signed_frame;
        frame.convertTo(signed_frame, CV_16SC1);
        cv::Mat noise(frame.size(), CV_16SC1);
        cv::RNG random(seed);
        random.fill(noise,
                    cv::RNG::UNIFORM,
                    -noise_amplitude,
                    noise_amplitude + 1);
        signed_frame += noise;
        signed_frame.convertTo(frame, CV_8UC1);
    }
    return frame;
}

// 检查显示 LUT 的对比度和白位映射，确认它不会溢出 0..255。
void test_tone_lut()
{
    const rectcam::ToneLut lut = rectcam::make_tone_lut();
    check(lut[0] == 0, "tone LUT keeps black at zero");
    check(lut[255] == 245, "tone LUT caps white at 245");
    check(lut[128] == 123, "tone LUT composes contrast and white rounding");
    check(lut[100] == 95, "tone LUT matches the Python two-stage LUT");
}

// 检查直线交点、透视中心、矩形面积和双分辨率缩放的数学一致性。
void test_geometry_and_scaling()
{
    const cv::Point2d parallel = rectcam::line_intersection(
        cv::Point2d(0, 0),
        cv::Point2d(1, 0),
        cv::Point2d(0, 2),
        cv::Point2d(1, 2));
    check(near(parallel.x, 0.0) && near(parallel.y, 1.0),
          "parallel-line fallback matches the source");

    const rectcam::Rectangle source = make_rectangle(10, 12, 20, 8);
    const rectcam::Rectangle scaled = rectcam::scale_rectangle(source, 2.0, 2.0);
    check(scaled.x == 20 && scaled.y == 24 && scaled.width == 40 &&
              scaled.height == 16,
          "bounding rectangle scales through right/bottom coordinates");
    check(scaled.corners[0] == cv::Point(20, 24) &&
              scaled.corners[1] == cv::Point(58, 24) &&
              scaled.corners[2] == cv::Point(58, 38) &&
              scaled.corners[3] == cv::Point(20, 38),
          "cyclic corner order survives scaling");
}

// 构造多个内外框和干扰框，验证几何过滤、同心合并以及历史目标关联。
void test_filters_merge_and_association()
{
    const rectcam::Rectangle threshold = make_rectangle(20, 20, 10, 8);
    check(rectcam::filter_rectangles({threshold}).size() == 1,
          "minimum bounding area is inclusive");
    const rectcam::Rectangle too_small = make_rectangle(20, 20, 10, 3);
    check(rectcam::filter_rectangles({too_small}).empty(),
          "a candidate below the default thresholds is rejected");

    const rectcam::Rectangle short_side = make_rectangle(20, 20, 12, 5);
    check(rectcam::filter_rectangles(
              {short_side}, 160, 96, 0.0, 6.0, 0.0, 1.0, 10.0)
              .empty(),
          "minimum side rejects a candidate when other filters allow it");
    check(rectcam::filter_rectangles(
              {short_side}, 160, 96, 0.0, 5.0, 0.0, 1.0, 10.0)
              .size() == 1,
          "minimum side boundary is inclusive");

    std::vector<rectcam::FilteredRectangle> concentric{
        {make_rectangle(6, 6, 8, 8), cv::Point2d(10, 10), 64.0},
        {make_rectangle(10, 6, 10, 8), cv::Point2d(15, 10), 80.0},
        {make_rectangle(16, 6, 8, 8), cv::Point2d(20, 10), 64.0},
    };
    const auto merged = rectcam::merge_concentric(concentric, 6.0);
    check(merged.size() == 2,
          "concentric merge remains order-dependent and non-transitive");
    check(merged[0].bounding_area == 80.0,
          "concentric group retains the largest AABB");

    const std::vector<rectcam::FilteredRectangle> exact_boundary{
        {make_rectangle(-4, -4, 8, 8), cv::Point2d(0, 0), 64.0},
        {make_rectangle(2, -4, 8, 8), cv::Point2d(6, 0), 64.0},
    };
    check(rectcam::merge_concentric(exact_boundary, 6.0).size() == 2,
          "center distance equal to the merge threshold does not merge");

    const rectcam::Rectangle predicted = make_rectangle(40, 30, 40, 20);
    const rectcam::Rectangle nearby = make_rectangle(43, 31, 38, 20);
    const rectcam::Rectangle distractor = make_rectangle(120, 70, 30, 15);
    const auto associated = rectcam::select_associated_rectangle(
        {distractor, nearby}, predicted);
    check(associated.has_value() && associated->x == nearby.x &&
              associated->y == nearby.y,
          "association rejects a distant distractor");
}

// 验证预测 ROI 不越界，并严格区分当前测量、160 ms HOLD 与超时 LOST。
void test_roi_and_temporal_hold()
{
    const auto roi = rectcam::predict_rectangle_roi(
        make_rectangle(40, 20, 20, 10));
    check(roi.has_value() && *roi == cv::Rect(24, 4, 52, 42),
          "predicted ROI uses floor/ceil expansion and minimum margins");

    rectcam::TemporalRectangleHold hold(120);
    const rectcam::Rectangle target = make_rectangle(20, 20, 40, 20);
    check(hold.update(target, 1000).status == rectcam::VisualStatus::kOk,
          "real measurement enters OK");
    const auto held_early = hold.update(std::nullopt, 1050);
    const auto held_boundary = hold.update(std::nullopt, 1120);
    check(held_early.status == rectcam::VisualStatus::kHold &&
              held_early.rectangle.has_value() &&
              held_boundary.status == rectcam::VisualStatus::kHold &&
              held_boundary.rectangle.has_value(),
          "misses through 120 ms retain only a display rectangle");
    const auto lost = hold.update(std::nullopt, 1121);
    check(lost.status == rectcam::VisualStatus::kLost &&
              !lost.rectangle.has_value(),
          "a miss older than 120 ms enters LOST");

    rectcam::TemporalRectangleHold no_hold(0);
    check(no_hold.update(target, 2000).status == rectcam::VisualStatus::kOk,
          "hold zero still accepts a real measurement");
    const auto immediate_lost = no_hold.update(std::nullopt, 2001);
    check(immediate_lost.status == rectcam::VisualStatus::kLost &&
              !immediate_lost.rectangle.has_value(),
          "hold zero enters LOST on the first miss");
}

// 从无锁开始连续两帧确认目标，随后验证已锁定帧优先走 ROI 路径。
void test_vision_processor_acquire_and_roi()
{
    rectcam::VisionProcessor processor;
    const cv::Mat initial = make_target_frame(60, 30);
    const rectcam::VisionResult pending = processor.process(initial, 1000);
    check(pending.global_attempted && !pending.roi_attempted &&
              !pending.has_measurement,
          "the first full-frame candidate waits for confirmation");
    const rectcam::VisionResult acquired = processor.process(initial, 1020);
    check(acquired.global_attempted && !acquired.roi_attempted,
          "confirmed acquisition uses the full detector");
    check(acquired.has_measurement && acquired.has_display &&
              acquired.status == rectcam::VisualStatus::kOk,
          "initial acquisition returns an OK measurement and display rectangle");

    const rectcam::Observation initial_observation =
        rectcam::rectangle_observation(acquired.measurement);
    check(initial_observation.valid &&
              near(initial_observation.center.x, 161.0, 6.0) &&
              near(initial_observation.center.y, 85.0, 6.0),
          "acquisition maps detector coordinates into capture coordinates");

    const cv::Mat moved = make_target_frame(63, 30);
    const rectcam::VisionResult tracked = processor.process(moved, 1040);
    check(tracked.roi_attempted && !tracked.global_attempted,
          "a nearby translated target stays on the ROI fast path");
    check(tracked.has_measurement && tracked.status == rectcam::VisualStatus::kOk,
          "ROI association retains the translated target");
    if (tracked.has_measurement && initial_observation.valid) {
        const rectcam::Observation moved_observation =
            rectcam::rectangle_observation(tracked.measurement);
        check(moved_observation.valid &&
                  near(moved_observation.center.x - initial_observation.center.x,
                       6.0,
                       2.0) &&
                  near(moved_observation.center.y - initial_observation.center.y,
                       0.0,
                       2.0),
              "ROI output preserves the capture-space translation");
    }
}

// ROI 首次漏检时同帧启动全局恢复，防止快速移动目标等待下一周期才重捕。
void test_vision_processor_global_recovery_on_first_miss()
{
    rectcam::VisionProcessor processor;
    check(!processor.process(make_target_frame(60, 30), 2000).has_measurement &&
              processor.process(make_target_frame(60, 30), 2020)
                  .has_measurement,
          "recovery test acquires its initial target");

    const rectcam::VisionResult recovered =
        processor.process(make_target_frame(5, 30), 2040);
    check(recovered.roi_attempted && recovered.global_attempted,
          "the first ROI miss immediately attempts full-frame recovery");
    check(recovered.recovered && recovered.has_measurement &&
              recovered.status == rectcam::VisualStatus::kOk,
          "full-frame fallback reacquires a target outside the predicted ROI");

    const cv::Mat blank = cv::Mat::zeros(
        rectcam::config::kDetectionHeight,
        rectcam::config::kDetectionWidth,
        CV_8UC1);
    const rectcam::VisionResult held = processor.process(blank, 2060);
    check(held.roi_attempted && held.global_attempted && !held.recovered,
          "an unrecovered first miss records both detector attempts");
    check(!held.has_measurement && held.has_display &&
              held.status == rectcam::VisualStatus::kHold,
          "an unrecovered miss holds only the display rectangle");
}

// 连续漏检越过两个时间边界，验证显示保持、停车以及 500 ms 后清除旧锚点。
void test_vision_processor_hold_lost_and_lock_clear()
{
    rectcam::VisionProcessor processor;
    check(!processor.process(make_target_frame(60, 30), 3000).has_measurement &&
              processor.process(make_target_frame(60, 30), 3020)
                  .has_measurement,
          "hold/lost test acquires its initial target");
    const cv::Mat blank = cv::Mat::zeros(
        rectcam::config::kDetectionHeight,
        rectcam::config::kDetectionWidth,
        CV_8UC1);

    const int hold_frames = rectcam::config::kVisionHoldMs / 20;
    for (int index = 1; index <= hold_frames; ++index) {
        const rectcam::VisionResult held =
            processor.process(blank, 3020 + index * 20);
        check(held.status == rectcam::VisualStatus::kHold &&
                  !held.has_measurement && held.has_display,
              "processor misses through the configured hold remain HOLD (miss " +
                  std::to_string(index) + ")");
        check(processor.last_detection_rectangle().has_value(),
              "the detector lock remains available during HOLD (miss " +
                  std::to_string(index) + ")");
    }

    const std::uint64_t lost_time =
        3020 + static_cast<std::uint64_t>(rectcam::config::kVisionHoldMs + 20);
    const rectcam::VisionResult lost = processor.process(blank, lost_time);
    check(lost.status == rectcam::VisualStatus::kLost &&
              !lost.has_measurement && !lost.has_display,
          "a processor miss after the configured hold enters LOST");
    check(!processor.last_detection_rectangle().has_value(),
          "entering LOST clears the ROI lock state");

    const rectcam::VisionResult searching = processor.process(blank,
                                                               lost_time + 20);
    check(!searching.roi_attempted && searching.global_attempted,
          "the frame after LOST returns to full-frame search");
}

// 把目标放到画面边缘，验证轮廓检测和 ROI 裁剪不会越界或错误丢弃有效框。
void test_detector_and_roi_boundary()
{
    cv::Mat frame = cv::Mat::zeros(
        rectcam::config::kDetectionHeight,
        rectcam::config::kDetectionWidth,
        CV_8UC1);
    cv::rectangle(frame, cv::Point(30, 25), cv::Point(130, 70), 255, 2);
    cv::Mat working = frame.clone();
    const auto rectangles = rectcam::detect_rectangles(working);
    const auto selected = rectcam::select_best_rectangle(rectangles);
    check(selected.has_value(), "synthetic outlined rectangle is detected");
    if (selected.has_value()) {
        check(selected->corners.size() == 4 && selected->width > selected->height,
              "detector returns four cyclic corners and the expected aspect");
    }

    const cv::Rect roi(20, 15, 120, 70);
    cv::Mat cropped = frame(roi).clone();
    const auto inside = rectcam::detect_rectangles(
        cropped,
        cv::Size(rectcam::config::kDetectionWidth,
                 rectcam::config::kDetectionHeight),
        roi.tl());
    check(!inside.empty(), "ROI detector maps a fully contained target");

    cv::Mat border = cv::Mat::zeros(60, 80, CV_8UC1);
    cv::rectangle(border, cv::Point(0, 10), cv::Point(50, 50), 255, 2);
    const auto clipped = rectcam::detect_rectangles(
        border,
        cv::Size(rectcam::config::kDetectionWidth,
                 rectcam::config::kDetectionHeight),
        cv::Point(20, 15));
    check(clipped.empty(), "internal ROI-edge pseudo rectangle is rejected");
}

// 用接近最小尺寸且处于不同像素相位的矩形检查下采样对齐敏感性。
void test_global_detector_near_minimum_alignment()
{
    int baseline_detections = 0;
    int global_detections = 0;
    for (int y_phase = 0; y_phase < 4; ++y_phase) {
        for (int x_phase = 0; x_phase < 4; ++x_phase) {
            cv::Mat frame = cv::Mat::zeros(
                rectcam::config::kDetectionHeight,
                rectcam::config::kDetectionWidth,
                CV_8UC1);
            const cv::Point top_left(24 + x_phase, 24 + y_phase);
            cv::rectangle(frame,
                          top_left,
                          top_left + cv::Point(11, 7),
                          cv::Scalar(255),
                          2,
                          cv::LINE_8);
            cv::Mat baseline_frame = frame.clone();
            const bool baseline_detected =
                rectcam::select_best_rectangle(
                    rectcam::detect_rectangles(baseline_frame))
                    .has_value();
            baseline_detections += baseline_detected ? 1 : 0;
            rectcam::VisionProcessor processor;
            const rectcam::VisionResult first =
                processor.process(frame, 4000);
            const rectcam::VisionResult result =
                processor.process(frame, 4020);
            global_detections += result.has_measurement ? 1 : 0;
            if (baseline_detected) {
                check(!first.has_measurement && result.global_attempted &&
                          result.has_measurement,
                      "configured global detector preserves each near-minimum "
                      "target accepted by the 160x96 baseline at pixel phase (" +
                          std::to_string(x_phase) + "," +
                          std::to_string(y_phase) + ")");
            }
        }
    }
    check(baseline_detections >= 14,
          "160x96 baseline detects at least 14/16 near-minimum alignments");
    check(global_detections >= baseline_detections,
          "configured global path does not reduce near-minimum alignment recall");

    cv::Mat low_noise(rectcam::config::kDetectionHeight,
                      rectcam::config::kDetectionWidth,
                      CV_8UC1);
    cv::RNG random(0x5A17U);
    random.fill(low_noise, cv::RNG::UNIFORM, 0, 31);
    rectcam::VisionProcessor processor;
    const rectcam::VisionResult noise_first =
        processor.process(low_noise, 4100);
    const rectcam::VisionResult noise_second =
        processor.process(low_noise, 4120);
    check(noise_first.global_attempted && !noise_first.has_measurement &&
              noise_second.global_attempted && !noise_second.has_measurement,
          "global detector rejects deterministic low-level sensor noise");
}

// 组合尺寸、对比度、模糊、噪声和像素相位，验证远距小目标召回及弱边 ROI 恢复。
void test_distant_target_recall_and_roi_fallback()
{
    const std::array<cv::Size, 4> target_sizes{{
        cv::Size(6, 4),
        cv::Size(8, 5),
        cv::Size(10, 6),
        cv::Size(12, 8),
    }};
    int detected = 0;
    int expected = 0;
    for (int condition = 0; condition < 2; ++condition) {
        for (std::size_t size_index = 0;
             size_index < target_sizes.size();
             ++size_index) {
            for (int y_phase = 0; y_phase < 4; ++y_phase) {
                for (int x_phase = 0; x_phase < 4; ++x_phase) {
                    const cv::Size size = target_sizes[size_index];
                    const bool medium_contrast = condition == 1;
                    const cv::Mat frame = make_distant_target_frame(
                        36 + x_phase,
                        28 + y_phase,
                        size.width,
                        size.height,
                        medium_contrast ? 152 : 252,
                        medium_contrast ? 0.65 : 0.0,
                        medium_contrast ? 5 : 0,
                        0x8200U + size_index * 101U +
                            static_cast<std::uint64_t>(y_phase * 4 + x_phase));
                    rectcam::VisionProcessor processor;
                    const rectcam::VisionResult first =
                        processor.process(frame, 5000);
                    const rectcam::VisionResult confirmed =
                        processor.process(frame, 5020);
                    ++expected;
                    detected += confirmed.has_measurement ? 1 : 0;
                    check(!first.has_measurement && confirmed.has_measurement,
                          "two-frame global acquisition retains distant "
                          "target size/phase/contrast sample");
                }
            }
        }
    }
    check(detected == expected && expected == 128,
          "full-resolution strict detector acquires all strong and medium "
          "distant-target samples");

    const cv::Mat weak = make_distant_target_frame(
        38, 31, 6, 4, 127, 0.85, 7, 64550U);
    rectcam::VisionProcessor searching;
    check(!searching.process(weak, 5100).has_measurement &&
              !searching.process(weak, 5120).has_measurement,
          "weak min-area fallback cannot create a new global lock");

    const cv::Mat strong = make_distant_target_frame(
        38, 31, 6, 4, 252);
    rectcam::VisionProcessor locked;
    check(!locked.process(strong, 5200).has_measurement &&
              locked.process(strong, 5220).has_measurement,
          "strict detector confirms a small target before fallback is allowed");
    const rectcam::VisionResult recovered = locked.process(weak, 5240);
    check(recovered.roi_attempted && recovered.roi_fallback_attempted &&
              recovered.roi_fallback_used && !recovered.global_attempted &&
              recovered.has_measurement &&
              recovered.status == rectcam::VisualStatus::kOk,
          "associated ROI fallback retains a weak distant target");

    int weak_recovered = 0;
    int weak_samples = 0;
    for (std::size_t size_index = 0;
         size_index < target_sizes.size();
         ++size_index) {
        for (int y_phase = 0; y_phase < 4; ++y_phase) {
            for (int x_phase = 0; x_phase < 4; ++x_phase) {
                const cv::Size size = target_sizes[size_index];
                const cv::Mat strong_sample = make_distant_target_frame(
                    36 + x_phase,
                    28 + y_phase,
                    size.width,
                    size.height,
                    252);
                const cv::Mat weak_sample = make_distant_target_frame(
                    36 + x_phase,
                    28 + y_phase,
                    size.width,
                    size.height,
                    127,
                    0.85,
                    7,
                    0xB400U + size_index * 101U +
                        static_cast<std::uint64_t>(y_phase * 4 + x_phase));
                rectcam::VisionProcessor weak_lock;
                (void)weak_lock.process(strong_sample, 5300);
                const rectcam::VisionResult strong_confirmed =
                    weak_lock.process(strong_sample, 5320);
                check(strong_confirmed.has_measurement,
                      "weak-recovery matrix confirms its strict target");
                const rectcam::VisionResult weak_result =
                    weak_lock.process(weak_sample, 5340);
                ++weak_samples;
                weak_recovered += weak_result.has_measurement ? 1 : 0;
            }
        }
    }
    check(weak_samples == 64 && weak_recovered >= 32,
          "corner-supported ROI fallback recovers at least half of the weak "
          "distant-target matrix");
}

// 让小目标逐帧移动并加入圆形/其他矩形，验证预测关联不断锁且不会跳到干扰物。
void test_distant_target_motion_and_distractors()
{
    rectcam::VisionProcessor jumping_acquisition;
    const cv::Mat left = make_distant_target_frame(8, 30, 10, 6, 252);
    const cv::Mat right = make_distant_target_frame(132, 30, 10, 6, 252);
    check(!jumping_acquisition.process(left, 5900).has_measurement &&
              !jumping_acquisition.process(right, 5920).has_measurement,
          "two distant one-frame candidates cannot confirm each other");

    rectcam::VisionProcessor processor;
    const cv::Mat initial = make_distant_target_frame(
        38, 31, 10, 6, 152, 0.65, 5, 0x9182U);
    check(!processor.process(initial, 6000).has_measurement &&
              processor.process(initial, 6020).has_measurement,
          "moving-target test confirms its initial distant target");

    const std::array<int, 3> positions{{44, 53, 44}};
    for (std::size_t index = 0; index < positions.size(); ++index) {
        const cv::Mat moved = make_distant_target_frame(
            positions[index],
            31,
            10,
            6,
            152,
            0.65,
            5,
            0xA100U + index);
        const rectcam::VisionResult result =
            processor.process(moved, 6040 + index * 20);
        check(result.has_measurement &&
                  result.status == rectcam::VisualStatus::kOk,
              "6-9 pixel motion and reversal retain a real measurement");
    }

    cv::Mat circle(rectcam::config::kDetectionHeight,
                   rectcam::config::kDetectionWidth,
                   CV_8UC1,
                   cv::Scalar(72));
    cv::circle(circle, cv::Point(52, 36), 6, cv::Scalar(220), 1, cv::LINE_8);
    rectcam::VisionProcessor circle_search;
    check(!circle_search.process(circle, 6200).has_measurement &&
              !circle_search.process(circle, 6220).has_measurement,
          "a stable small circle cannot pass global rectangle acquisition");

    cv::Mat triangle(rectcam::config::kDetectionHeight,
                     rectcam::config::kDetectionWidth,
                     CV_8UC1,
                     cv::Scalar(72));
    const std::vector<cv::Point> points{
        cv::Point(40, 42), cv::Point(50, 26), cv::Point(60, 42)};
    cv::polylines(triangle,
                  points,
                  true,
                  cv::Scalar(220),
                  1,
                  cv::LINE_8);
    rectcam::VisionProcessor triangle_search;
    check(!triangle_search.process(triangle, 6300).has_measurement &&
              !triangle_search.process(triangle, 6320).has_measurement,
          "a stable triangle cannot pass global rectangle acquisition");

    rectcam::VisionProcessor ellipse_lock;
    const cv::Mat small_target = make_distant_target_frame(
        38, 31, 8, 5, 252);
    check(!ellipse_lock.process(small_target, 6400).has_measurement &&
              ellipse_lock.process(small_target, 6420).has_measurement,
          "ellipse rejection test confirms its initial rectangle");
    cv::Mat ellipse(rectcam::config::kDetectionHeight,
                    rectcam::config::kDetectionWidth,
                    CV_8UC1,
                    cv::Scalar(72));
    cv::ellipse(ellipse,
                cv::Point(42, 33),
                cv::Size(4, 2),
                0.0,
                0.0,
                360.0,
                cv::Scalar(127),
                1,
                cv::LINE_8);
    cv::GaussianBlur(ellipse, ellipse, cv::Size(3, 3), 0.85, 0.85);
    const rectcam::VisionResult ellipse_result =
        ellipse_lock.process(ellipse, 6440);
    check(!ellipse_result.has_measurement &&
              ellipse_result.status == rectcam::VisualStatus::kHold,
          "an ellipse near a lost small target cannot refresh the lock "
          "(roi_fallback_used=" +
              std::to_string(ellipse_result.roi_fallback_used ? 1 : 0) +
              ", global=" +
              std::to_string(ellipse_result.global_attempted ? 1 : 0) + ")");
}

// 低清轮廓破碎时使用 320x192 ROI，随后验证短时旧锚点能帮助重新捕获。
void test_high_resolution_roi_and_anchor_reacquire()
{
    const cv::Mat initial_low = make_distant_target_frame(
        60, 30, 10, 6, 252);
    const cv::Mat initial_capture = make_capture_target_frame(
        120, 60, 20, 12);
    const cv::Mat blank_low(rectcam::config::kDetectionHeight,
                            rectcam::config::kDetectionWidth,
                            CV_8UC1,
                            cv::Scalar(72));
    const cv::Mat blank_capture(rectcam::config::kImageHeight,
                                rectcam::config::kImageWidth,
                                CV_8UC1,
                                cv::Scalar(72));
    rectcam::VisionProcessor processor;
    check(!processor.process(initial_low, initial_capture, 7000)
               .has_measurement &&
              processor.process(initial_low, initial_capture, 7020)
                  .has_measurement,
          "high-resolution ROI test acquires its initial low-resolution target");

    const cv::Mat shifted_capture = make_capture_target_frame(
        126, 60, 20, 12);
    const rectcam::VisionResult tracked =
        processor.process(blank_low, shifted_capture, 7040);
    check(tracked.roi_attempted && !tracked.global_attempted &&
              tracked.has_measurement &&
              tracked.status == rectcam::VisualStatus::kOk,
          "native ROI keeps a target when the same low-resolution frame is blank");

    for (std::uint64_t held_ms = 20;
         held_ms <= static_cast<std::uint64_t>(rectcam::config::kVisionHoldMs);
         held_ms += 20) {
        const rectcam::VisionResult held =
            processor.process(blank_low, blank_capture, 7040 + held_ms);
        check(held.status == rectcam::VisualStatus::kHold,
              "native-path miss remains HOLD through the configured window");
    }
    const std::uint64_t lost_time =
        7040 + static_cast<std::uint64_t>(rectcam::config::kVisionHoldMs + 20);
    const rectcam::VisionResult lost =
        processor.process(blank_low, blank_capture, lost_time);
    check(lost.status == rectcam::VisualStatus::kLost &&
              processor.last_detection_rectangle().has_value(),
          "LOST stops output but retains the visual reacquisition anchor");

    const rectcam::VisionResult reacquired =
        processor.process(blank_low, shifted_capture, lost_time + 20);
    check(reacquired.has_measurement &&
              reacquired.status == rectcam::VisualStatus::kOk,
          "native ROI reacquires from the retained anchor after control is LOST");

    rectcam::VisionProcessor expiry;
    check(!expiry.process(initial_low, initial_capture, 8000).has_measurement &&
              expiry.process(initial_low, initial_capture, 8020)
                  .has_measurement,
          "anchor-expiry test acquires its initial target");
    const rectcam::VisionResult expired_candidate =
        expiry.process(initial_low, initial_capture, 8521);
    check(expired_candidate.status == rectcam::VisualStatus::kLost &&
              !expired_candidate.has_measurement &&
              !expired_candidate.roi_attempted &&
              expired_candidate.global_attempted &&
              !expiry.last_detection_rectangle().has_value(),
          "a candidate after 500 ms cannot refresh an expired anchor");
    const rectcam::VisionResult reacquired_after_expiry =
        expiry.process(initial_low, initial_capture, 8541);
    check(reacquired_after_expiry.has_measurement &&
              reacquired_after_expiry.status == rectcam::VisualStatus::kOk,
          "an expired anchor requires a fresh two-frame global acquisition");
}

// 无锁时每八帧才运行昂贵的原图全局搜索，并在发现候选后紧接下一帧确认。
void test_periodic_high_resolution_global_recovery()
{
    const cv::Mat capture = make_capture_target_frame(
        134, 86, 18, 12, 112);
    cv::Mat downsampled;
    cv::resize(capture,
               downsampled,
               cv::Size(rectcam::config::kDetectionWidth,
                        rectcam::config::kDetectionHeight),
               0.0,
               0.0,
               cv::INTER_AREA);
    cv::Mat low_work = downsampled.clone();
    check(!rectcam::select_best_rectangle(
               rectcam::detect_rectangles(low_work))
               .has_value(),
          "INTER_AREA loses the weak rectangle that remains valid at capture resolution");
    rectcam::VisionProcessor processor;

    const rectcam::VisionResult first =
        processor.process(downsampled, capture, 9000);
    check(first.global_attempted && !first.has_measurement,
          "the first native global candidate waits for confirmation");
    const rectcam::VisionResult confirmed = processor.process(
        downsampled,
        capture,
        9020);
    check(confirmed.global_attempted && confirmed.recovered &&
              confirmed.has_measurement &&
              confirmed.status == rectcam::VisualStatus::kOk,
          "the next-frame native confirmation recovers a low-resolution miss");
}

// 验证原图 12x7 量级小目标可恢复，同时调度器不会每帧耗费原图全局算力。
void test_native_small_target_recovery_and_scheduler()
{
    const cv::Mat blank_low(rectcam::config::kDetectionHeight,
                            rectcam::config::kDetectionWidth,
                            CV_8UC1,
                            cv::Scalar(72));
    const cv::Mat native_target = make_native_distant_target_frame(
        134, 86, 12, 7, 132, true, 3, 0x9012U);
    rectcam::VisionProcessor processor;
    const rectcam::VisionResult first =
        processor.process(blank_low, native_target, 11000);
    check(first.native_global_attempted && first.native_global_candidate &&
              !first.has_measurement,
          "the first native 12x7 candidate waits for confirmation");
    const rectcam::VisionResult confirmed = processor.process(
        blank_low,
        native_target,
        11020);
    check(confirmed.native_global_attempted &&
              confirmed.native_global_candidate &&
              confirmed.native_global_used && confirmed.recovered &&
              confirmed.has_measurement,
          "two native samples acquire a 12x7 target invisible to low global");

    rectcam::VisionProcessor starvation;
    const cv::Mat intermittent_low = make_distant_target_frame(
        28, 24, 8, 5, 252);
    const rectcam::VisionResult starvation_first =
        starvation.process(intermittent_low, native_target, 12000);
    check(starvation_first.low_global_candidate &&
              starvation_first.native_global_candidate &&
              !starvation_first.has_measurement,
          "both low and native candidates can remain independently pending");
    const cv::Mat shifted_low_candidate = make_distant_target_frame(
        118, 24, 8, 5, 252);
    const rectcam::VisionResult starvation_recovered = starvation.process(
        shifted_low_candidate,
        native_target,
        12020);
    check(starvation_recovered.low_global_candidate &&
              starvation_recovered.native_global_attempted &&
              starvation_recovered.native_global_used &&
              starvation_recovered.has_measurement,
          "a non-confirming low candidate cannot starve native confirmation");

    int confirmed_weak_pairs = 0;
    for (int sample = 0; sample < 64; ++sample) {
        const int x = 132 + sample % 4;
        const int y = 84 + (sample / 4) % 4;
        const cv::Mat first_sample = make_native_distant_target_frame(
            x,
            y,
            12,
            7,
            132,
            true,
            4,
            0xD000U + static_cast<std::uint64_t>(sample * 2));
        const cv::Mat second_sample = make_native_distant_target_frame(
            x,
            y,
            12,
            7,
            132,
            true,
            4,
            0xD001U + static_cast<std::uint64_t>(sample * 2));
        rectcam::VisionProcessor weak_pair;
        (void)weak_pair.process(blank_low, first_sample, 12100);
        const rectcam::VisionResult pair_result =
            weak_pair.process(blank_low, second_sample, 12120);
        confirmed_weak_pairs += pair_result.has_measurement ? 1 : 0;
    }
    check(confirmed_weak_pairs >= 32,
          "native recovery confirms at least half of noisy 12x7 frame pairs "
          "(confirmed=" + std::to_string(confirmed_weak_pairs) + ")");
}

// 原图确认失败不能形成无限重试；同一帧仍应让低清全局路径获得执行机会。
void test_native_retry_is_bounded_and_yields_to_low_global()
{
    const cv::Mat blank_low(rectcam::config::kDetectionHeight,
                            rectcam::config::kDetectionWidth,
                            CV_8UC1,
                            cv::Scalar(72));
    const cv::Mat candidate_a = make_native_distant_target_frame(
        48, 70, 12, 7, 180, false, 0);
    const cv::Mat candidate_b = make_native_distant_target_frame(
        220, 70, 12, 7, 180, false, 0);
    rectcam::VisionProcessor alternating;
    int native_attempts = 0;
    for (int frame = 0; frame < 20; ++frame) {
        const rectcam::VisionResult result = alternating.process(
            blank_low,
            frame % 2 == 0 ? candidate_a : candidate_b,
            12500 + static_cast<std::uint64_t>(frame * 20));
        native_attempts += result.native_global_attempted ? 1 : 0;
        check(!result.has_measurement,
              "alternating unrelated native candidates cannot confirm");
    }
    check(native_attempts == 6,
          "native confirmation adds only one retry after each 8-frame search");

    const cv::Mat initial_low = make_distant_target_frame(
        30, 30, 10, 6, 252);
    const cv::Mat initial_capture = make_capture_target_frame(
        60, 60, 20, 12);
    const cv::Mat blank_capture(rectcam::config::kImageHeight,
                                rectcam::config::kImageWidth,
                                CV_8UC1,
                                cv::Scalar(72));
    const cv::Mat stale_candidate_a = make_native_distant_target_frame(
        180, 70, 12, 7, 180, false, 0);
    const cv::Mat stale_candidate_b = make_native_distant_target_frame(
        260, 70, 12, 7, 180, false, 0);
    rectcam::VisionProcessor stale;
    check(!stale.process(initial_low, initial_capture, 16000).has_measurement &&
              stale.process(initial_low, initial_capture, 16020)
                  .has_measurement,
          "native retry fallback test acquires its initial target");
    for (int frame = 2;
         frame < rectcam::config::kHighResolutionRecoveryEveryFrames;
         ++frame) {
        (void)stale.process(
            blank_low,
            blank_capture,
            16000 + static_cast<std::uint64_t>(frame * 20));
    }
    const rectcam::VisionResult first_native = stale.process(
        blank_low,
        stale_candidate_a,
        16000 + static_cast<std::uint64_t>(
                    rectcam::config::kHighResolutionRecoveryEveryFrames * 20));
    check(first_native.native_global_candidate &&
              !first_native.has_measurement,
          "a stale-lock native distractor starts only a pending confirmation");
    const rectcam::VisionResult low_recovered = stale.process(
        initial_low,
        stale_candidate_b,
        16020 + static_cast<std::uint64_t>(
                    rectcam::config::kHighResolutionRecoveryEveryFrames * 20));
    check(low_recovered.native_global_attempted &&
              low_recovered.low_global_attempted &&
              low_recovered.low_global_used &&
              low_recovered.has_measurement,
          "a failed native retry yields to associated low-resolution recovery");
}

// 在旧锚点尚未过期时，验证原图小 ROI 可以从长一点的漏检中找回同一目标。
void test_stale_anchor_native_recovery()
{
    const cv::Mat initial_low = make_distant_target_frame(
        30, 30, 10, 6, 252);
    const cv::Mat initial_capture = make_capture_target_frame(
        60, 60, 20, 12);
    const cv::Mat blank_low(rectcam::config::kDetectionHeight,
                            rectcam::config::kDetectionWidth,
                            CV_8UC1,
                            cv::Scalar(72));
    const cv::Mat blank_capture(rectcam::config::kImageHeight,
                                rectcam::config::kImageWidth,
                                CV_8UC1,
                                cv::Scalar(72));
    rectcam::VisionProcessor processor;
    check(!processor.process(initial_low, initial_capture, 13000)
               .has_measurement &&
              processor.process(initial_low, initial_capture, 13020)
                  .has_measurement,
          "stale-anchor recovery test acquires its initial target");
    for (int frame = 2;
         frame < rectcam::config::kHighResolutionRecoveryEveryFrames;
         ++frame) {
        (void)processor.process(
            blank_low,
            blank_capture,
            13000 + static_cast<std::uint64_t>(frame * 20));
    }
    cv::Mat moved_capture = make_native_distant_target_frame(
        106, 62, 12, 7, 180, false, 0);
    cv::rectangle(moved_capture,
                  cv::Point(220, 50),
                  cv::Point(239, 61),
                  cv::Scalar(180),
                  1,
                  cv::LINE_8);
    const rectcam::VisionResult pending = processor.process(
        blank_low,
        moved_capture,
        13000 + static_cast<std::uint64_t>(
                    rectcam::config::kHighResolutionRecoveryEveryFrames * 20));
    check(pending.native_global_attempted &&
              pending.native_global_candidate &&
              !pending.native_global_used && !pending.has_measurement,
          "a stale-anchor native candidate cannot take over in one frame");
    const rectcam::VisionResult recovered = processor.process(
        blank_low,
        moved_capture,
        13020 + static_cast<std::uint64_t>(
                    rectcam::config::kHighResolutionRecoveryEveryFrames * 20));
    check(recovered.native_global_attempted &&
              !recovered.low_global_attempted &&
              recovered.native_global_used && recovered.recovered &&
              recovered.has_measurement &&
              recovered.status == rectcam::VisualStatus::kOk,
          "a stale anchor uses native full recovery instead of stacking low global");
    if (recovered.has_measurement) {
        const rectcam::Observation recovered_observation =
            rectcam::rectangle_observation(recovered.measurement);
        check(recovered_observation.valid &&
                  recovered_observation.center.x < 160.0,
              "native association selects the nearby target over a larger distractor");
    }
}

// 120 ms 恢复时限按真实时间触发，不应受“每八帧”计数器当前相位影响。
void test_stale_native_recovery_deadline_is_phase_independent()
{
    const cv::Mat initial_low = make_distant_target_frame(
        30, 30, 10, 6, 252);
    const cv::Mat initial_capture = make_capture_target_frame(
        60, 60, 20, 12);
    const cv::Mat blank_low(rectcam::config::kDetectionHeight,
                            rectcam::config::kDetectionWidth,
                            CV_8UC1,
                            cv::Scalar(72));
    const cv::Mat blank_capture(rectcam::config::kImageHeight,
                                rectcam::config::kImageWidth,
                                CV_8UC1,
                                cv::Scalar(72));
    const cv::Mat moved_capture = make_native_distant_target_frame(
        106, 62, 12, 7, 180, false, 0);

    rectcam::VisionProcessor processor;
    check(!processor.process(initial_low, initial_capture, 23000)
               .has_measurement &&
              processor.process(initial_low, initial_capture, 23020)
                  .has_measurement,
          "phase-independent recovery test acquires its initial target");
    check(processor.process(initial_low, initial_capture, 23040)
              .has_measurement &&
              processor.process(initial_low, initial_capture, 23060)
                  .has_measurement,
          "two refreshes place the last lock between periodic recovery frames");
    for (std::uint64_t now_ms = 23080; now_ms <= 23160; now_ms += 20) {
        (void)processor.process(blank_low, blank_capture, now_ms);
    }

    const rectcam::VisionResult pending = processor.process(
        blank_low, moved_capture, 23180);
    check(pending.native_global_attempted &&
              pending.native_global_candidate &&
              !pending.has_measurement &&
              pending.status == rectcam::VisualStatus::kHold,
          "the 120 ms stale deadline starts native recovery off-cycle");
    const rectcam::VisionResult recovered = processor.process(
        blank_low, moved_capture, 23200);
    check(recovered.native_global_attempted &&
              recovered.native_global_used &&
              recovered.has_measurement &&
              recovered.status == rectcam::VisualStatus::kOk,
          "off-cycle native confirmation completes before the 160 ms hold");
}

// 原图恢复无候选时，本帧继续低清搜索，避免昂贵路径失败后白白浪费一帧。
void test_native_miss_yields_to_low_global_same_frame()
{
    const cv::Mat initial_low = make_distant_target_frame(
        30, 30, 10, 6, 252);
    const cv::Mat initial_capture = make_capture_target_frame(
        60, 60, 20, 12);
    const cv::Mat blank_low(rectcam::config::kDetectionHeight,
                            rectcam::config::kDetectionWidth,
                            CV_8UC1,
                            cv::Scalar(72));
    const cv::Mat blank_capture(rectcam::config::kImageHeight,
                                rectcam::config::kImageWidth,
                                CV_8UC1,
                                cv::Scalar(72));

    rectcam::VisionProcessor processor;
    check(!processor.process(initial_low, initial_capture, 24000)
               .has_measurement &&
              processor.process(initial_low, initial_capture, 24020)
                  .has_measurement,
          "same-frame fallback test acquires its initial target");
    for (std::uint64_t now_ms = 24040; now_ms <= 24140; now_ms += 20) {
        (void)processor.process(blank_low, blank_capture, now_ms);
    }

    const rectcam::VisionResult recovered = processor.process(
        initial_low, blank_capture, 24160);
    check(recovered.native_global_attempted &&
              !recovered.native_global_candidate &&
              recovered.low_global_attempted &&
              recovered.low_global_used &&
              recovered.has_measurement,
          "a native miss yields to an associated low candidate in the same frame");
}

// 500 ms 锚点过期必须同时清掉原图待确认候选，防止陈旧目标突然恢复成已锁定。
void test_anchor_expiry_clears_native_confirmation()
{
    const cv::Mat initial_low = make_distant_target_frame(
        30, 30, 10, 6, 252);
    const cv::Mat initial_capture = make_capture_target_frame(
        60, 60, 20, 12);
    const cv::Mat blank_low(rectcam::config::kDetectionHeight,
                            rectcam::config::kDetectionWidth,
                            CV_8UC1,
                            cv::Scalar(72));
    const cv::Mat blank_capture(rectcam::config::kImageHeight,
                                rectcam::config::kImageWidth,
                                CV_8UC1,
                                cv::Scalar(72));
    const cv::Mat moved_low = make_distant_target_frame(
        53, 31, 8, 5, 252);
    const cv::Mat moved_capture = make_native_distant_target_frame(
        106, 62, 12, 7, 180, false, 0);

    rectcam::VisionProcessor processor;
    check(!processor.process(initial_low, initial_capture, 25000)
               .has_measurement &&
              processor.process(initial_low, initial_capture, 25020)
                  .has_measurement,
          "native-expiry test acquires its initial target");
    for (std::uint64_t now_ms = 25040; now_ms <= 25140; now_ms += 20) {
        (void)processor.process(blank_low, blank_capture, now_ms);
    }
    const rectcam::VisionResult pending = processor.process(
        blank_low, moved_capture, 25500);
    check(pending.native_global_attempted &&
              pending.native_global_candidate &&
              !pending.has_measurement,
          "a native candidate can be pending just before anchor expiry");

    const rectcam::VisionResult expired = processor.process(
        moved_low, moved_capture, 25521);
    check(!expired.has_measurement &&
              !expired.native_global_attempted &&
              !expired.native_global_used &&
              !processor.last_detection_rectangle().has_value(),
          "anchor expiry discards native pending state before reacquisition");
    const rectcam::VisionResult reacquired = processor.process(
        moved_low, moved_capture, 25541);
    check(reacquired.has_measurement &&
              reacquired.status == rectcam::VisualStatus::kOk,
          "an expired native pending target requires two fresh low samples");
}

// 用多种小椭圆和圆形验证高分辨率恢复仍要求四边支撑，不能只靠 minAreaRect 误锁。
void test_native_recovery_rejects_round_distractor()
{
    const cv::Mat blank_low(rectcam::config::kDetectionHeight,
                            rectcam::config::kDetectionWidth,
                            CV_8UC1,
                            cv::Scalar(72));
    cv::Mat circle(rectcam::config::kImageHeight,
                   rectcam::config::kImageWidth,
                   CV_8UC1,
                   cv::Scalar(72));
    cv::circle(circle,
               cv::Point(140, 90),
               6,
               cv::Scalar(150),
               1,
               cv::LINE_8);
    cv::GaussianBlur(circle, circle, cv::Size(3, 3), 0.65, 0.65);
    rectcam::VisionProcessor processor;
    for (int frame = 0;
         frame <= rectcam::config::kHighResolutionRecoveryEveryFrames * 2;
         ++frame) {
        const rectcam::VisionResult result = processor.process(
            blank_low,
            circle,
            14000 + static_cast<std::uint64_t>(frame * 20));
        check(!result.has_measurement,
              "native small-target recovery rejects a round distractor");
    }

    const std::array<cv::Size, 6> ellipse_axes{{
        cv::Size(4, 3),
        cv::Size(5, 3),
        cv::Size(6, 3),
        cv::Size(6, 4),
        cv::Size(8, 4),
        cv::Size(10, 5),
    }};
    for (std::size_t index = 0; index < ellipse_axes.size(); ++index) {
        cv::Mat ellipse(rectcam::config::kImageHeight,
                        rectcam::config::kImageWidth,
                        CV_8UC1,
                        cv::Scalar(72));
        cv::ellipse(ellipse,
                    cv::Point(140, 90),
                    ellipse_axes[index],
                    0.0,
                    0.0,
                    360.0,
                    cv::Scalar(150),
                    1,
                    cv::LINE_8);
        cv::GaussianBlur(ellipse, ellipse, cv::Size(3, 3), 0.65, 0.65);
        rectcam::VisionProcessor ellipse_processor;
        const std::uint64_t start =
            14500 + static_cast<std::uint64_t>(index * 100);
        const rectcam::VisionResult first = ellipse_processor.process(
            blank_low, ellipse, start);
        const rectcam::VisionResult second = ellipse_processor.process(
            blank_low, ellipse, start + 20);
        check(!first.has_measurement && !second.has_measurement,
              "native recovery rejects pixelated small ellipse sample " +
                  std::to_string(index));
    }
}

// 连续 200 帧移动弱边目标，检查长时间运行中的 ROI 恢复稳定性和状态连续性。
void test_long_weak_native_roi_sequence()
{
    const cv::Mat initial_low = make_distant_target_frame(
        60, 38, 8, 5, 252);
    const cv::Mat initial_capture = make_capture_target_frame(
        120, 76, 16, 10);
    const cv::Mat blank_low(rectcam::config::kDetectionHeight,
                            rectcam::config::kDetectionWidth,
                            CV_8UC1,
                            cv::Scalar(72));
    rectcam::VisionProcessor processor;
    check(!processor.process(initial_low, initial_capture, 15000)
               .has_measurement &&
              processor.process(initial_low, initial_capture, 15020)
                  .has_measurement,
          "long weak sequence acquires its initial target");

    int valid_frames = 0;
    int current_miss_streak = 0;
    int maximum_miss_streak = 0;
    int fallback_frames = 0;
    for (int frame = 0; frame < 200; ++frame) {
        const int phase = frame % 12;
        const int x_offset = phase <= 6 ? phase / 2 : (12 - phase) / 2;
        const int y_offset = (frame / 7) % 3 - 1;
        const cv::Mat weak_capture = make_native_distant_target_frame(
            120 + x_offset,
            76 + y_offset,
            16,
            10,
            132,
            true,
            3,
            0xC000U + static_cast<std::uint64_t>(frame));
        const rectcam::VisionResult result = processor.process(
            blank_low,
            weak_capture,
            15040 + static_cast<std::uint64_t>(frame * 20));
        fallback_frames += result.roi_fallback_used ? 1 : 0;
        if (result.has_measurement) {
            ++valid_frames;
            current_miss_streak = 0;
        } else {
            ++current_miss_streak;
            maximum_miss_streak = std::max(maximum_miss_streak,
                                           current_miss_streak);
        }
    }
    check(valid_frames >= 180,
          "weak native ROI sequence retains at least 90 percent measurements");
    check(maximum_miss_streak <= 6,
          "weak native ROI sequence never misses longer than the control hold");
    check(fallback_frames > 0,
          "weak native ROI sequence exercises the relaxed fallback path");
}

// 原图首次发现只建立 provisional 候选，下一帧关联成功后才允许正式锁定。
void test_high_resolution_provisional_acquisition()
{
    const cv::Mat first_low = make_distant_target_frame(
        67, 43, 10, 6, 252);
    const cv::Mat blank_low(rectcam::config::kDetectionHeight,
                            rectcam::config::kDetectionWidth,
                            CV_8UC1,
                            cv::Scalar(72));
    const cv::Mat capture = make_capture_target_frame(
        134, 86, 20, 12);
    rectcam::VisionProcessor processor;

    const rectcam::VisionResult pending =
        processor.process(first_low, capture, 10000);
    check(!pending.has_measurement && pending.global_attempted,
          "one low-resolution observation creates only a provisional target");
    const rectcam::VisionResult confirmed =
        processor.process(blank_low, capture, 10020);
    check(confirmed.global_attempted && confirmed.roi_attempted &&
              confirmed.recovered && confirmed.has_measurement &&
              confirmed.status == rectcam::VisualStatus::kOk,
          "a native ROI confirms an intermittent low-resolution acquisition");
}

// 检查 BGR/RGB 两种显示路径的对角线、FPS 和 LOST 颜色，防止通道颠倒。
void test_overlay_colors()
{
    cv::Mat image = cv::Mat::zeros(192, 320, CV_8UC3);
    const rectcam::Rectangle rectangle = make_rectangle(50, 45, 120, 60);
    bool drawn = false;
    rectcam::draw_rectangle_overlay(image, rectangle, &drawn);
    rectcam::draw_text_overlays(image, 60.0, &rectangle);
    check(drawn, "overlay accepts a valid rectangle");

    cv::Mat overlay_mask;
    cv::inRange(image, cv::Scalar(220, 220, 220), cv::Scalar(220, 220, 220),
                overlay_mask);
    cv::Mat diagonal_mask;
    cv::inRange(image, cv::Scalar(0, 128, 255), cv::Scalar(0, 128, 255),
                diagonal_mask);
    cv::Mat fps_mask;
    cv::inRange(image, cv::Scalar(255, 220, 0), cv::Scalar(255, 220, 0),
                fps_mask);
    check(cv::countNonZero(overlay_mask) > 0,
          "sides, center, inner circle, and target text use softened white");
    check(cv::countNonZero(diagonal_mask) > 0,
          "diagonals use the configured orange BGR color");
    check(cv::countNonZero(fps_mask) > 0,
          "FPS text uses the configured cyan BGR color");

    cv::Mat hold_image = cv::Mat::zeros(192, 320, CV_8UC3);
    rectcam::draw_text_overlays(
        hold_image,
        60.0,
        &rectangle,
        false,
        true,
        rectcam::VisualStatus::kHold);
    cv::Mat hold_mask;
    cv::inRange(hold_image,
                cv::Scalar(0, 128, 255),
                cv::Scalar(0, 128, 255),
                hold_mask);
    check(cv::countNonZero(hold_mask) > 0,
          "HOLD status text uses the configured orange BGR color");

    cv::Mat lost_image = cv::Mat::zeros(192, 320, CV_8UC3);
    rectcam::draw_text_overlays(
        lost_image,
        60.0,
        nullptr,
        false,
        true,
        rectcam::VisualStatus::kLost);
    cv::Mat lost_mask;
    cv::inRange(lost_image,
                cv::Scalar(0, 0, 255),
                cv::Scalar(0, 0, 255),
                lost_mask);
    check(cv::countNonZero(lost_mask) > 0,
          "LOST status remains visible in red without a stale rectangle");

    cv::Mat rgb_image = cv::Mat::zeros(192, 320, CV_8UC3);
    rectcam::draw_rectangle_overlay(
        rgb_image,
        rectangle,
        nullptr,
        rectcam::config::kCircleRadiusRatio,
        rectcam::config::kCircleSegments,
        rectcam::config::kLineThickness,
        rectcam::DrawColorOrder::kRgb);
    rectcam::draw_text_overlays(
        rgb_image,
        60.0,
        &rectangle,
        true,
        true,
        rectcam::VisualStatus::kOk,
        rectcam::DrawColorOrder::kRgb);
    cv::Mat rgb_diagonal_mask;
    cv::inRange(rgb_image,
                cv::Scalar(255, 128, 0),
                cv::Scalar(255, 128, 0),
                rgb_diagonal_mask);
    cv::Mat rgb_fps_mask;
    cv::inRange(rgb_image,
                cv::Scalar(0, 220, 255),
                cv::Scalar(0, 220, 255),
                rgb_fps_mask);
    check(cv::countNonZero(rgb_diagonal_mask) > 0,
          "RGB display keeps the orange diagonal channel order");
    check(cv::countNonZero(rgb_fps_mask) > 0,
          "RGB display keeps the cyan FPS channel order");
}

} // namespace

int main()
{
    test_tone_lut();
    test_geometry_and_scaling();
    test_filters_merge_and_association();
    test_roi_and_temporal_hold();
    test_vision_processor_acquire_and_roi();
    test_vision_processor_global_recovery_on_first_miss();
    test_vision_processor_hold_lost_and_lock_clear();
    test_detector_and_roi_boundary();
    test_global_detector_near_minimum_alignment();
    test_distant_target_recall_and_roi_fallback();
    test_distant_target_motion_and_distractors();
    test_high_resolution_roi_and_anchor_reacquire();
    test_periodic_high_resolution_global_recovery();
    test_native_small_target_recovery_and_scheduler();
    test_native_retry_is_bounded_and_yields_to_low_global();
    test_stale_anchor_native_recovery();
    test_stale_native_recovery_deadline_is_phase_independent();
    test_native_miss_yields_to_low_global_same_frame();
    test_anchor_expiry_clears_native_confirmation();
    test_native_recovery_rejects_round_distractor();
    test_long_weak_native_roi_sequence();
    test_high_resolution_provisional_acquisition();
    test_overlay_colors();
    if (failures != 0) {
        std::cerr << failures << " vision host test(s) failed\n";
        return 1;
    }
    std::cout << "vision host tests passed\n";
    return 0;
}
