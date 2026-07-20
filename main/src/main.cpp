#include "main.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>

#include <opencv2/imgproc.hpp>

#include "config.hpp"
#include "control.hpp"
#include "maix_basic.hpp"
#include "maix_camera.hpp"
#include "maix_image_cv.hpp"
#include "maix_key.hpp"
#include "runtime.hpp"
#include "vision.hpp"

using namespace maix;

namespace {

using rectcam::config::kCameraBufferCount;
using rectcam::config::kCameraExposureUs;
using rectcam::config::kCameraFps;
using rectcam::config::kCameraGainMax;
using rectcam::config::kCameraGainMin;
using rectcam::config::kCameraReadTimeoutMs;
using rectcam::config::kCameraSettleFrames;
using rectcam::config::kCameraWarmupFrames;
using rectcam::config::kDetectionHeight;
using rectcam::config::kDetectionWidth;
using rectcam::config::kImageHeight;
using rectcam::config::kImageWidth;

void boot_stage(const char *stage)
{
    std::fprintf(stderr, "[BOOT] %s\n", stage);
    std::fflush(stderr);
}

const char *ae_mode_name(maix::camera::AeMode mode)
{
    switch (mode) {
    case maix::camera::AeMode::Auto:
        return "Auto";
    case maix::camera::AeMode::Manual:
        return "Manual";
    case maix::camera::AeMode::Invalid:
    default:
        return "Invalid";
    }
}

int configure_camera(maix::camera::Camera &camera)
{
    boot_stage("camera_auto_exposure_begin");
    const maix::camera::AeMode auto_mode =
        camera.exp_mode(maix::camera::AeMode::Auto);
    if (auto_mode != maix::camera::AeMode::Auto) {
        throw std::runtime_error("failed to enable automatic exposure for warmup");
    }
    boot_stage("camera_warmup_begin");
    camera.skip_frames(kCameraWarmupFrames);
    boot_stage("camera_warmup_done");

    const int initial_exposure = camera.exposure();
    const int initial_gain = camera.gain();
    const maix::camera::AeMode initial_mode = camera.exp_mode();
    if (initial_exposure <= 0 || initial_gain <= 0) {
        throw std::runtime_error("camera exposure/gain readback is invalid");
    }
    std::printf(
        "[INFO] camera controls initial exposure_us=%d, gain=%d, ae_mode=%s\n",
        initial_exposure,
        initial_gain,
        ae_mode_name(initial_mode));

    const double raw_gain =
        static_cast<double>(initial_exposure) * static_cast<double>(initial_gain) /
        static_cast<double>(kCameraExposureUs);
    const int target_gain = std::max(
        kCameraGainMin,
        std::min(kCameraGainMax, static_cast<int>(std::nearbyint(raw_gain))));
    std::printf(
        "[INFO] brightness compensation initial exposure_us=%d, gain=%d; "
        "target exposure_us=%d, computed_gain=%.1f, applied_target_gain=%d\n",
        initial_exposure,
        initial_gain,
        kCameraExposureUs,
        raw_gain,
        target_gain);

    const maix::camera::AeMode manual_mode =
        camera.exp_mode(maix::camera::AeMode::Manual);
    if (manual_mode != maix::camera::AeMode::Manual) {
        throw std::runtime_error("failed to enable manual exposure");
    }
    camera.gain(target_gain);
    camera.exposure(kCameraExposureUs);
    boot_stage("camera_settle_begin");
    camera.skip_frames(kCameraSettleFrames);
    boot_stage("camera_settle_done");

    const int final_exposure = camera.exposure();
    const int final_gain = camera.gain();
    const maix::camera::AeMode final_mode = camera.exp_mode();
    std::printf(
        "[INFO] camera controls after settings exposure_us=%d, gain=%d, ae_mode=%s\n",
        final_exposure,
        final_gain,
        ae_mode_name(final_mode));
    if (final_mode != maix::camera::AeMode::Manual ||
        final_exposure <= 0 || final_gain <= 0) {
        throw std::runtime_error("camera did not retain manual exposure controls");
    }

    const double exposure_error =
        std::abs(static_cast<double>(final_exposure - kCameraExposureUs)) /
        static_cast<double>(kCameraExposureUs);
    const double gain_error =
        std::abs(static_cast<double>(final_gain - target_gain)) /
        static_cast<double>(target_gain);
    if (exposure_error > rectcam::config::kExposureTolerance ||
        gain_error > rectcam::config::kGainTolerance) {
        throw std::runtime_error("camera exposure/gain readback tolerance exceeded");
    }

    const double brightness_ratio =
        static_cast<double>(final_exposure) * static_cast<double>(final_gain) /
        (static_cast<double>(initial_exposure) * static_cast<double>(initial_gain));
    std::printf(
        "[INFO] brightness compensation final exposure-gain ratio=%.3f\n",
        brightness_ratio);
    return target_gain;
}

void validate_gray_frame(const cv::Mat &gray)
{
    if (gray.empty() || gray.type() != CV_8UC1) {
        throw std::runtime_error("camera did not return CV_8UC1 grayscale");
    }
    if (gray.cols != kImageWidth || gray.rows != kImageHeight) {
        throw std::runtime_error("camera returned an unexpected frame size");
    }
}

int app_main(int, char **)
{
    boot_stage("app_main_enter");
    boot_stage("key_listener_begin");
    maix::peripheral::key::add_default_listener();
    boot_stage("key_listener_done");

    boot_stage("controller_create_begin");
    rectcam::GimbalController controller(kImageWidth, kImageHeight);
    boot_stage("controller_create_done");
    rectcam::AsyncDisplay display;
    std::unique_ptr<maix::camera::Camera> camera;

    try {
        boot_stage("camera_create_begin");
        camera = std::make_unique<maix::camera::Camera>(
            kImageWidth,
            kImageHeight,
            maix::image::FMT_GRAYSCALE,
            nullptr,
            kCameraFps,
            kCameraBufferCount,
            true,
            false);
        boot_stage("camera_create_done");
        if (!camera->is_opened()) {
            throw std::runtime_error("camera failed to open");
        }
        boot_stage("camera_configure_begin");
        const int requested_gain = configure_camera(*camera);
        boot_stage("camera_configure_done");
        boot_stage("display_start_begin");
        display.start();
        boot_stage("display_start_done");
        boot_stage("controller_arm_begin");
        controller.arm();
        boot_stage("controller_arm_done");

        std::printf(
            "[INFO] MaixCAM Pro camera format=GRAYSCALE, requested fps=%.1f, "
            "readback=%.1f, buffer=%d\n",
            kCameraFps,
            camera->fps(),
            camera->buff_num());
        std::printf(
            "[INFO] MaixCAM Pro camera gain target=%d, readback=%d, exposure_us=%d\n",
            requested_gain,
            camera->gain(),
            camera->exposure());
        std::printf(
            "[INFO] Init done, starting main loop (%s)\n",
            rectcam::config::kBuildVersion);
        std::printf(
            "[INFO] native exact detector every frame; capture=%dx%d ROI=%dx%d "
            "global=%dx%d ROI scale=%.2f immediate global recovery=%d\n",
            kImageWidth,
            kImageHeight,
            kDetectionWidth,
            kDetectionHeight,
            rectcam::config::kGlobalDetectionWidth,
            rectcam::config::kGlobalDetectionHeight,
            rectcam::config::kRoiSearchScale,
            rectcam::config::kGlobalRecoveryOnFirstMiss ? 1 : 0);
        std::printf(
            "[INFO] asynchronous latest-frame display every %d vision frame(s)\n",
            rectcam::config::kDisplayEveryFrames);
        std::printf(
            "[INFO] M0 gimbal control enabled; canonical %dx%d, Pan %d RPM, Tilt %d RPM\n",
            rectcam::config::kControlWidth,
            rectcam::config::kControlHeight,
            rectcam::config::kPanMaximumRpm,
            rectcam::config::kTiltMaximumRpm);

        rectcam::VisionProcessor vision;
        rectcam::RollingFps fps_meter;
        rectcam::PerformanceProfiler profiler;
        cv::Mat detector_frame(kDetectionHeight, kDetectionWidth, CV_8UC1);
        std::uint64_t frame_index = 0;
        int consecutive_read_failures = 0;
        bool camera_faulted = false;
        const auto handle_camera_read_failure =
            [&](const char *detail,
                std::uint64_t wall_start_us,
                std::uint64_t wall_end_us) {
                profiler.record_read_failure(wall_start_us, wall_end_us);
                ++consecutive_read_failures;
                if (!camera_faulted) {
                    controller.set_source_fault(true);
                    camera_faulted = true;
                }
                std::fprintf(
                    stderr,
                    "[WARN] camera read failure %d/3: %s\n",
                    consecutive_read_failures,
                    detail);
                if (consecutive_read_failures >= 3) {
                    throw std::runtime_error(
                        "camera failed three consecutive reads");
                }
            };

        while (!maix::app::need_exit()) {
            controller.ensure_healthy();
            display.ensure_healthy();

            const std::uint64_t frame_start_us = maix::time::ticks_us();
            std::unique_ptr<maix::image::Image> image;
            try {
                image.reset(camera->read(true, kCameraReadTimeoutMs));
            } catch (const maix::err::Exception &exception) {
                handle_camera_read_failure(
                    exception.what(), frame_start_us, maix::time::ticks_us());
                continue;
            }
            const std::uint64_t read_end_us = maix::time::ticks_us();
            if (!image) {
                handle_camera_read_failure(
                    "camera returned no image", frame_start_us, read_end_us);
                continue;
            }
            const double fps = fps_meter.tick(frame_start_us);
            consecutive_read_failures = 0;
            if (camera_faulted) {
                controller.set_source_fault(false);
                camera_faulted = false;
            }

            cv::Mat gray;
            maix::err::check_raise(
                maix::image::image2cv(*image, gray, false, false),
                "image2cv failed");
            validate_gray_frame(gray);
            cv::resize(
                gray,
                detector_frame,
                cv::Size(kDetectionWidth, kDetectionHeight),
                0.0,
                0.0,
                cv::INTER_AREA);
            const std::uint64_t prep_end_us = maix::time::ticks_us();

            const std::uint32_t now_ms = static_cast<std::uint32_t>(
                maix::time::ticks_ms() & 0xFFFFFFFFULL);
            const rectcam::VisionResult result =
                vision.process(detector_frame, now_ms);
            const std::uint64_t vision_end_us = maix::time::ticks_us();

            rectcam::Observation observation{};
            if (result.has_measurement) {
                observation = rectcam::rectangle_observation(result.measurement);
            }
            controller.update(observation, result.status, now_ms);
            const std::uint64_t control_end_us = maix::time::ticks_us();

            if (frame_index % rectcam::config::kDisplayEveryFrames == 0) {
                display.submit(
                    gray,
                    result.has_display ? &result.display : nullptr,
                    fps,
                    result.status);
            }
            ++frame_index;
            const std::uint64_t frame_end_us = maix::time::ticks_us();

            rectcam::FrameTiming timing{};
            timing.wall_start_us = frame_start_us;
            timing.wall_end_us = frame_end_us;
            timing.read_us = read_end_us - frame_start_us;
            timing.prep_us = prep_end_us - read_end_us;
            timing.vision_us = vision_end_us - prep_end_us;
            timing.control_us = control_end_us - vision_end_us;
            timing.total_us = frame_end_us - frame_start_us;
            std::string performance_report;
            if (profiler.add(
                    timing,
                    result,
                    display.consume_stats(),
                    performance_report)) {
                std::printf("%s\n", performance_report.c_str());
                std::printf(
                    "[CAM] exposure_us=%d, gain=%d, ae_mode=%s\n",
                    camera->exposure(),
                    camera->gain(),
                    ae_mode_name(camera->exp_mode()));
                std::printf("[CTRL] %s\n", controller.summary().c_str());
                std::printf("[LINK] %s\n", controller.link_summary().c_str());
            }
        }

        const bool controller_closed_safely = controller.close();
        display.stop();
        if (!controller_closed_safely) {
            throw std::runtime_error(
                "M0 command channel did not close in a confirmed safe state");
        }
        return 0;
    } catch (...) {
        try {
            controller.set_source_fault(true);
        } catch (...) {
        }
        if (!controller.close()) {
            std::fprintf(
                stderr,
                "[FATAL] M0 command channel safety shutdown was not confirmed\n");
        }
        display.stop();
        throw;
    }
}

} // namespace

int main(int argc, char **argv)
{
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    boot_stage("process_enter");
    maix::sys::register_default_signal_handle();
    boot_stage("signal_handler_ready");
    CATCH_EXCEPTION_RUN_RETURN(app_main, -1, argc, argv);
}
