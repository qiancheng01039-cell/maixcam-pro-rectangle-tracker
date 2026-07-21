#include "main.h"

// 应用总入口。它只负责“组织”各模块，不在这里重复实现算法：
// 安全启动 UART -> 初始化灰度相机 -> AE 预热并固定 12 ms 曝光 -> 启动异步显示
// -> 逐帧读取、缩小、检测、控制、统计 -> 按键/异常退出时依次停车和释放资源。
// 这种顺序非常重要：先建立安全通信，才能保证相机初始化失败时云台仍会停止。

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

// 启动阶段日志写到 stderr 并立即刷新。设备若卡住，可从最后一条 [BOOT] 定位步骤。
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

// 先让自动曝光观察环境，再把曝光缩短到 12 ms，并按“曝光×增益近似等亮度”计算
// 新增益。这样减少运动拖影的同时，尽量保持画面亮度；最后读取实际值做容差校验。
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

// 相机驱动回传后再次确认尺寸和类型，避免错误格式进入 OpenCV 热路径。
void validate_gray_frame(const cv::Mat &gray)
{
    if (gray.empty() || gray.type() != CV_8UC1) {
        throw std::runtime_error("camera did not return CV_8UC1 grayscale");
    }
    if (gray.cols != kImageWidth || gray.rows != kImageHeight) {
        throw std::runtime_error("camera returned an unexpected frame size");
    }
}

// 真正的应用生命周期。局部对象配合 RAII：函数正常返回或抛出异常时，析构函数
// 都会自动停止线程、关闭 UART 和释放多媒体资源。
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
            "[INFO] detector capture=%dx%d low-global=%dx%d native-ROI=enabled "
            "native-global-period=%d anchor=%dms ROI scale=%.2f\n",
            kImageWidth,
            kImageHeight,
            kDetectionWidth,
            kDetectionHeight,
            rectcam::config::kHighResolutionRecoveryEveryFrames,
            rectcam::config::kVisionReacquireAnchorMs,
            rectcam::config::kRoiSearchScale);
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
        // 连续读帧失败采用“立即停控、允许两次恢复、第三次退出”的策略。一次超时可能
        // 只是驱动抖动，不能立刻结束；但从第一次失败起云台就必须停止，不能沿用旧命令。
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

        // 主循环每次迭代处理一帧。need_exit 会响应机身 OK 键、MaixVision 停止和系统退出。
        while (!maix::app::need_exit()) {
            // 先检查后台线程，避免显示/UART 已故障而视觉还继续产生运动命令。
            controller.ensure_healthy();
            display.ensure_healthy();

            // camera->read 的 true 表示阻塞等待新帧，250 ms 超时防止驱动永久卡死。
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
            // 这里的 fps 由真实帧到达时间计算；camera->fps() 只是配置回读，不能代替它。
            const double fps = fps_meter.tick(frame_start_us);
            consecutive_read_failures = 0;
            if (camera_faulted) {
                controller.set_source_fault(false);
                camera_faulted = false;
            }

            // image2cv(copy=false) 尽量让 OpenCV 直接查看相机内存，减少一次整帧复制。
            // gray 的生命周期不能超过 image；本循环内所有视觉处理都在 image 释放前完成。
            cv::Mat gray;
            maix::err::check_raise(
                maix::image::image2cv(*image, gray, false, false),
                "image2cv failed");
            validate_gray_frame(gray);
            // INTER_AREA 适合缩小图像：它综合覆盖区域像素，比随便抽样更不易让细线消失。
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
            // 同时传入低清图和原图。VisionProcessor 自己决定本帧使用便宜全局搜索，
            // 还是原图小 ROI；调用者不需要复制两套状态机。
            const rectcam::VisionResult result =
                vision.process(detector_frame, gray, now_ms);
            const std::uint64_t vision_end_us = maix::time::ticks_us();

            // 只有 has_measurement 才生成控制观测。HOLD 的 display 旧框不会被错误地
            // 当成新测量注入滤波器，控制器只按历史速度进行有限时预测。
            rectcam::Observation observation{};
            if (result.has_measurement) {
                observation = rectcam::rectangle_observation(result.measurement);
            }
            controller.update(observation, result.status, now_ms);
            const std::uint64_t control_end_us = maix::time::ticks_us();

            // 每四帧向显示线程提交一次。取模为 0 表示第 0、4、8... 帧；检测和控制
            // 仍然逐帧执行，因此降低屏幕刷新不会降低云台控制更新频率。
            if (frame_index % rectcam::config::kDisplayEveryFrames == 0) {
                display.submit(
                    gray,
                    result.has_display ? &result.display : nullptr,
                    fps,
                    result.status);
            }
            ++frame_index;
            const std::uint64_t frame_end_us = maix::time::ticks_us();

            // 分段耗时使用同一微秒时钟相减。报告能区分瓶颈来自读帧、缩放、视觉、
            // 控制还是显示，避免仅凭一个总 FPS 猜测优化方向。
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

        // 正常退出也先让控制器确认 STOP/DISABLE，再停显示；安全停车失败会返回错误。
        const bool controller_closed_safely = controller.close();
        display.stop();
        if (!controller_closed_safely) {
            throw std::runtime_error(
                "M0 command channel did not close in a confirmed safe state");
        }
        return 0;
    } catch (...) {
        // catch(...) 捕获所有异常类型。清理代码本身也可能失败，所以内部再用小 try/catch，
        // 尽最大努力停车，同时保留原异常给最外层打印。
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
