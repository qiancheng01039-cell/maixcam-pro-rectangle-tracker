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

void test_tone_lut()
{
    const rectcam::ToneLut lut = rectcam::make_tone_lut();
    check(lut[0] == 0, "tone LUT keeps black at zero");
    check(lut[255] == 245, "tone LUT caps white at 245");
    check(lut[128] == 123, "tone LUT composes contrast and white rounding");
    check(lut[100] == 95, "tone LUT matches the Python two-stage LUT");
}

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

void test_roi_and_temporal_hold()
{
    const auto roi = rectcam::predict_rectangle_roi(
        make_rectangle(40, 20, 20, 10));
    check(roi.has_value() && *roi == cv::Rect(28, 8, 44, 34),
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

    for (int index = 1; index <= 6; ++index) {
        const rectcam::VisionResult held =
            processor.process(blank, 3020 + index * 20);
        check(held.status == rectcam::VisualStatus::kHold &&
                  !held.has_measurement && held.has_display,
              "processor misses through 120 ms remain HOLD (miss " +
                  std::to_string(index) + ")");
        check(processor.last_detection_rectangle().has_value(),
              "the detector lock remains available during HOLD (miss " +
                  std::to_string(index) + ")");
    }

    const rectcam::VisionResult lost = processor.process(blank, 3160);
    check(lost.status == rectcam::VisualStatus::kLost &&
              !lost.has_measurement && !lost.has_display,
          "a processor miss after 120 ms enters LOST");
    check(!processor.last_detection_rectangle().has_value(),
          "entering LOST clears the ROI lock state");

    const rectcam::VisionResult searching = processor.process(blank, 3180);
    check(!searching.roi_attempted && searching.global_attempted,
          "the frame after LOST returns to full-frame search");
}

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

    for (std::uint64_t now_ms = 7060; now_ms <= 7160; now_ms += 20) {
        const rectcam::VisionResult held =
            processor.process(blank_low, blank_capture, now_ms);
        check(held.status == rectcam::VisualStatus::kHold,
              "native-path miss remains HOLD through the 120 ms control window");
    }
    const rectcam::VisionResult lost =
        processor.process(blank_low, blank_capture, 7180);
    check(lost.status == rectcam::VisualStatus::kLost &&
              processor.last_detection_rectangle().has_value(),
          "LOST stops output but retains the visual reacquisition anchor");

    const rectcam::VisionResult reacquired =
        processor.process(blank_low, shifted_capture, 7200);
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
    for (int frame = 1;
         frame < rectcam::config::kHighResolutionRecoveryEveryFrames;
         ++frame) {
        const rectcam::VisionResult pending = processor.process(
            downsampled,
            capture,
            9000 + static_cast<std::uint64_t>(frame * 20));
        check(!pending.has_measurement,
              "low-resolution misses cannot prematurely confirm native recovery");
    }
    const rectcam::VisionResult confirmed = processor.process(
        downsampled,
        capture,
        9000 + static_cast<std::uint64_t>(
                   rectcam::config::kHighResolutionRecoveryEveryFrames * 20));
    check(confirmed.global_attempted && confirmed.recovered &&
              confirmed.has_measurement &&
              confirmed.status == rectcam::VisualStatus::kOk,
          "two independent native global samples recover a low-resolution miss");
}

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
    test_high_resolution_provisional_acquisition();
    test_overlay_colors();
    if (failures != 0) {
        std::cerr << failures << " vision host test(s) failed\n";
        return 1;
    }
    std::cout << "vision host tests passed\n";
    return 0;
}
