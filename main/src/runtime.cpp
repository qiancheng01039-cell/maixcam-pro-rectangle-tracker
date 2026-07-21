#include "runtime.hpp"

// 本文件处理“不应该阻塞视觉热路径”的工作：机身屏幕显示和性能统计。
// 显示采用单元素最新帧槽：如果屏幕还没画完，新帧会覆盖旧待显示帧。这样画面可能
// 少显示几帧，但永远尽量显示最新状态，不会让 30 ms 的 show() 拖慢检测和控制。

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <memory>
#include <stdexcept>
#include <sstream>

#include <opencv2/imgproc.hpp>

#if defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#include "config.hpp"
#include "maix_basic.hpp"
#include "maix_display.hpp"
#include "maix_image_cv.hpp"
#include "vision.hpp"

namespace rectcam {

AsyncDisplay::~AsyncDisplay()
{
    stop();
}

// 创建工作线程后等待初始化结果，确保 start 返回时屏幕已可用或异常已明确回传。
void AsyncDisplay::start()
{
    std::unique_lock<std::mutex> lock(mutex_);
    if (worker_.joinable()) {
        return;
    }
    started_ = false;
    stop_requested_ = false;
    pending_ = false;
    error_ = nullptr;
    worker_ = std::thread(&AsyncDisplay::run, this);
    initialized_.wait(lock, [this]() { return started_ || error_ != nullptr; });
    const std::exception_ptr error = error_;
    lock.unlock();
    if (error != nullptr) {
        if (worker_.joinable()) {
            worker_.join();
        }
        std::rethrow_exception(error);
    }
}

// clone() 复制灰度图，保证主线程下一帧复用相机缓冲时，显示线程仍持有稳定数据。
// pending_ 已存在时直接覆盖并记 dropped，这属于主动丢弃过时显示帧。
void AsyncDisplay::submit(
    const cv::Mat &gray,
    const Rectangle *rectangle,
    double fps,
    VisualStatus status)
{
    if (gray.empty() || gray.type() != CV_8UC1) {
        throw std::invalid_argument("display input must be non-empty CV_8UC1");
    }
    cv::Mat copy = gray.clone();
    std::lock_guard<std::mutex> lock(mutex_);
    if (error_ != nullptr) {
        std::rethrow_exception(error_);
    }
    if (!worker_.joinable() || stop_requested_) {
        throw std::runtime_error("display worker is not running");
    }
    ++stats_.submitted;
    if (pending_) {
        ++stats_.dropped;
    }
    pending_gray_ = std::move(copy);
    pending_has_rectangle_ = rectangle != nullptr && rectangle->valid();
    if (pending_has_rectangle_) {
        pending_rectangle_ = *rectangle;
    }
    pending_fps_ = fps;
    pending_status_ = status;
    pending_ = true;
    wake_.notify_one();
}

void AsyncDisplay::ensure_healthy()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (error_ != nullptr) {
        std::rethrow_exception(error_);
    }
}

DisplayStats AsyncDisplay::consume_stats()
{
    std::lock_guard<std::mutex> lock(mutex_);
    DisplayStats result = stats_;
    stats_ = DisplayStats{};
    return result;
}

void AsyncDisplay::stop() noexcept
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_requested_ = true;
        pending_ = false;
    }
    wake_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

// 工作线程入口声明 noexcept：所有异常都捕获进 error_，再由主线程 ensure_healthy
// 重新抛出。异常不能跨线程自动传播，因此必须显式保存 exception_ptr。
void AsyncDisplay::run() noexcept
{
    try {
        maix::display::Display display;
#if defined(__linux__)
        const long display_tid = ::syscall(SYS_gettid);
        if (::setpriority(PRIO_PROCESS,
                          static_cast<id_t>(display_tid),
                          config::kDisplayWorkerNice) != 0) {
            std::fprintf(stderr,
                         "[WARN] display worker priority adjustment failed: %s\n",
                         std::strerror(errno));
        }
#endif
        {
            std::lock_guard<std::mutex> lock(mutex_);
            started_ = true;
        }
        initialized_.notify_all();

        const ToneLut display_tone_lut = make_tone_lut();
        cv::Mat rgb;
        for (;;) {
            cv::Mat gray;
            bool has_rectangle = false;
            Rectangle rectangle{};
            double fps = 0.0;
            VisualStatus status = VisualStatus::kLost;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this]() { return stop_requested_ || pending_; });
                if (stop_requested_) {
                    break;
                }
                gray = std::move(pending_gray_);
                has_rectangle = pending_has_rectangle_;
                rectangle = pending_rectangle_;
                fps = pending_fps_;
                status = pending_status_;
                pending_ = false;
            }

            const std::uint64_t draw_start = maix::time::ticks_us();
            apply_tone_lut_in_place(gray, display_tone_lut);
            cv::cvtColor(gray, rgb, cv::COLOR_GRAY2RGB);
            if (has_rectangle) {
                bool drawn = false;
                draw_rectangle_overlay(
                    rgb,
                    rectangle,
                    &drawn,
                    config::kCircleRadiusRatio,
                    config::kCircleSegments,
                    config::kLineThickness,
                    DrawColorOrder::kRgb);
                if (!drawn) {
                    has_rectangle = false;
                }
            }
            draw_text_overlays(
                rgb,
                fps,
                has_rectangle ? &rectangle : nullptr,
                true,
                true,
                status,
                DrawColorOrder::kRgb);
            const std::uint64_t draw_end = maix::time::ticks_us();

            std::unique_ptr<maix::image::Image> image(
                maix::image::cv2image(rgb, false, false));
            if (!image) {
                throw std::runtime_error("cv2image failed for display frame");
            }
            maix::err::check_raise(
                display.show(*image, maix::image::FIT_CONTAIN),
                "display.show failed");
            const std::uint64_t show_end = maix::time::ticks_us();

            std::lock_guard<std::mutex> lock(mutex_);
            stats_.draw_us += draw_end - draw_start;
            stats_.show_us += show_end - draw_end;
            stats_.maximum_show_us = std::max(
                stats_.maximum_show_us, show_end - draw_end);
            ++stats_.shown;
        }
    } catch (...) {
        std::lock_guard<std::mutex> lock(mutex_);
        error_ = std::current_exception();
        stop_requested_ = true;
        started_ = true;
        initialized_.notify_all();
    }
}

// FPS=1/平均帧间隔。使用 30 帧滑动窗，既不会像瞬时值乱跳，也能较快反映负载变化。
double RollingFps::tick(std::uint64_t now_us)
{
    if (previous_us_ != 0) {
        const std::uint64_t interval = now_us - previous_us_;
        if (count_ < intervals_.size()) {
            intervals_[next_] = interval;
            sum_us_ += interval;
            ++count_;
        } else {
            sum_us_ -= intervals_[next_];
            intervals_[next_] = interval;
            sum_us_ += interval;
        }
        next_ = (next_ + 1) % intervals_.size();
    }
    previous_us_ = now_us;
    if (count_ == 0 || sum_us_ == 0) {
        return 0.0;
    }
    return static_cast<double>(count_) * 1000000.0 /
           static_cast<double>(sum_us_);
}

void PerformanceProfiler::record_read_failure(
    std::uint64_t wall_start_us,
    std::uint64_t wall_end_us)
{
    if (wall_window_start_us_ == 0) {
        wall_window_start_us_ = wall_start_us;
    }
    wall_window_end_us_ = std::max(wall_window_end_us_, wall_end_us);
    ++read_failures_;
}

bool PerformanceProfiler::add(
    const FrameTiming &timing,
    const VisionResult &result,
    const DisplayStats &display,
    std::string &report)
{
    if (wall_window_start_us_ == 0) {
        wall_window_start_us_ = timing.wall_start_us;
    }
    wall_window_end_us_ = std::max(wall_window_end_us_, timing.wall_end_us);
    ++frames_;
    read_us_ += timing.read_us;
    prep_us_ += timing.prep_us;
    vision_us_ += timing.vision_us;
    control_us_ += timing.control_us;
    total_us_ += timing.total_us;
    draw_us_ += display.draw_us;
    show_us_ += display.show_us;
    maximum_vision_us_ = std::max(maximum_vision_us_, timing.vision_us);
    maximum_show_us_ = std::max(maximum_show_us_, display.maximum_show_us);
    detect_ok_ += result.has_measurement ? 1U : 0U;
    valid_ += result.has_measurement ? 1U : 0U;
    roi_ += result.roi_attempted ? 1U : 0U;
    roi_exact_used_ += result.roi_exact_used ? 1U : 0U;
    roi_fallback_attempted_ += result.roi_fallback_attempted ? 1U : 0U;
    roi_fallback_used_ += result.roi_fallback_used ? 1U : 0U;
    global_ += result.global_attempted ? 1U : 0U;
    low_global_attempted_ += result.low_global_attempted ? 1U : 0U;
    low_global_candidate_ += result.low_global_candidate ? 1U : 0U;
    low_global_used_ += result.low_global_used ? 1U : 0U;
    native_global_attempted_ += result.native_global_attempted ? 1U : 0U;
    native_global_candidate_ += result.native_global_candidate ? 1U : 0U;
    native_global_used_ += result.native_global_used ? 1U : 0U;
    recover_ += result.recovered ? 1U : 0U;
    hold_ += result.status == VisualStatus::kHold ? 1U : 0U;
    lost_ += result.status == VisualStatus::kLost ? 1U : 0U;
    if (result.has_measurement) {
        consecutive_misses_ = 0;
    } else {
        ++consecutive_misses_;
        maximum_miss_streak_ = std::max(maximum_miss_streak_,
                                        consecutive_misses_);
    }
    display_submitted_ += display.submitted;
    display_shown_ += display.shown;
    display_dropped_ += display.dropped;

    if (frames_ < static_cast<std::uint64_t>(config::kPerformanceWindowFrames)) {
        return false;
    }

    const double divisor = static_cast<double>(frames_) * 1000.0;
    const double average_total_ms = static_cast<double>(total_us_) / divisor;
    const std::uint64_t wall_elapsed_us =
        wall_window_end_us_ > wall_window_start_us_
            ? wall_window_end_us_ - wall_window_start_us_
            : 0U;
    const double measured_fps = wall_elapsed_us > 0U
        ? static_cast<double>(frames_) * 1000000.0 /
              static_cast<double>(wall_elapsed_us)
        : 0.0;
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(2)
           << "[PERF] avg ms read=" << static_cast<double>(read_us_) / divisor
           << " prep=" << static_cast<double>(prep_us_) / divisor
           << " vision=" << static_cast<double>(vision_us_) / divisor
           << " control=" << static_cast<double>(control_us_) / divisor
           << " draw=" << static_cast<double>(draw_us_) / divisor
           << " show=" << static_cast<double>(show_us_) / divisor
           << " total=" << average_total_ms
           << " fps=" << measured_fps
           << "; max vision=" << static_cast<double>(maximum_vision_us_) / 1000.0
           << " show=" << static_cast<double>(maximum_show_us_) / 1000.0
           << "; detect=" << frames_ << '/' << frames_
           << " detect_ok=" << detect_ok_ << '/' << frames_
           << " valid=" << valid_ << '/' << frames_
           << "; state hold=" << hold_
           << " lost=" << lost_
           << " miss_max=" << maximum_miss_streak_
           << "; roi=" << roi_
           << " roi_ok=" << roi_exact_used_
           << " roi_fb=" << roi_fallback_used_ << '/'
           << roi_fallback_attempted_
           << " global=" << global_
           << " low_g=" << low_global_used_ << '/'
           << low_global_candidate_ << '/' << low_global_attempted_
           << " native_g=" << native_global_used_ << '/'
           << native_global_candidate_ << '/' << native_global_attempted_
           << " recover=" << recover_
           << " read_fail=" << read_failures_
           << " display=" << display_shown_ << '/' << display_submitted_
           << " dropped=" << display_dropped_;
    report = stream.str();
    const std::uint64_t next_window_start_us = wall_window_end_us_;
    reset();
    wall_window_start_us_ = next_window_start_us;
    wall_window_end_us_ = next_window_start_us;
    return true;
}

void PerformanceProfiler::reset()
{
    frames_ = 0;
    read_us_ = 0;
    prep_us_ = 0;
    vision_us_ = 0;
    control_us_ = 0;
    total_us_ = 0;
    draw_us_ = 0;
    show_us_ = 0;
    maximum_vision_us_ = 0;
    maximum_show_us_ = 0;
    detect_ok_ = 0;
    valid_ = 0;
    roi_ = 0;
    roi_exact_used_ = 0;
    roi_fallback_attempted_ = 0;
    roi_fallback_used_ = 0;
    global_ = 0;
    low_global_attempted_ = 0;
    low_global_candidate_ = 0;
    low_global_used_ = 0;
    native_global_attempted_ = 0;
    native_global_candidate_ = 0;
    native_global_used_ = 0;
    recover_ = 0;
    hold_ = 0;
    lost_ = 0;
    maximum_miss_streak_ = consecutive_misses_;
    display_submitted_ = 0;
    display_shown_ = 0;
    display_dropped_ = 0;
    read_failures_ = 0;
}

} // namespace rectcam
