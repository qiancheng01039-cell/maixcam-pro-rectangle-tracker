#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <mutex>
#include <string>
#include <thread>

#include <opencv2/core.hpp>

#include "rect_types.hpp"

namespace rectcam {

// 异步显示线程累计量。submitted 是视觉线程提交数，shown 是实际显示数；
// dropped 表示旧待显示帧被新帧替换，这是主动降延迟而非视觉漏检。
struct DisplayStats {
    std::uint64_t draw_us = 0;
    std::uint64_t show_us = 0;
    std::uint64_t maximum_show_us = 0;
    std::uint64_t submitted = 0;
    std::uint64_t shown = 0;
    std::uint64_t dropped = 0;
};

class AsyncDisplay {
public:
    AsyncDisplay() = default;
    ~AsyncDisplay();

    AsyncDisplay(const AsyncDisplay &) = delete;
    AsyncDisplay &operator=(const AsyncDisplay &) = delete;

    // 创建显示线程并等待其完成 Display 初始化；初始化失败会回传异常。
    void start();
    // 深拷贝一帧并覆盖单元素待显示槽。该接口绝不阻塞等待上一帧显示完毕。
    void submit(const cv::Mat &gray,
                const Rectangle *rectangle,
                double fps,
                VisualStatus status);
    void ensure_healthy();
    DisplayStats consume_stats();
    // 幂等停止，唤醒并回收工作线程；用于正常退出和异常清理。
    void stop() noexcept;

private:
    void run() noexcept;

    std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable initialized_;
    std::thread worker_;
    bool started_ = false;
    bool stop_requested_ = false;
    bool pending_ = false;
    std::exception_ptr error_;
    cv::Mat pending_gray_;
    bool pending_has_rectangle_ = false;
    Rectangle pending_rectangle_{};
    double pending_fps_ = 0.0;
    VisualStatus pending_status_ = VisualStatus::kLost;
    DisplayStats stats_{};
};

class RollingFps {
public:
    // 用最近 30 个帧间隔计算端到端视觉 FPS，区别于 Camera::fps() 配置回读。
    double tick(std::uint64_t now_us);

private:
    std::array<std::uint64_t, 30> intervals_{};
    std::size_t count_ = 0;
    std::size_t next_ = 0;
    std::uint64_t sum_us_ = 0;
    std::uint64_t previous_us_ = 0;
};

struct FrameTiming {
    // 全部字段为微秒。wall_* 用于包含丢帧的真实墙钟吞吐，其余用于阶段剖析。
    std::uint64_t wall_start_us = 0;
    std::uint64_t wall_end_us = 0;
    std::uint64_t read_us = 0;
    std::uint64_t prep_us = 0;
    std::uint64_t vision_us = 0;
    std::uint64_t control_us = 0;
    std::uint64_t total_us = 0;
};

class PerformanceProfiler {
public:
    // 读帧失败也计入墙钟统计，避免只统计成功帧而虚高 FPS。
    void record_read_failure(
        std::uint64_t wall_start_us,
        std::uint64_t wall_end_us);

    bool add(
        const FrameTiming &timing,
        const VisionResult &result,
        const DisplayStats &display,
        std::string &report);

private:
    void reset();

    std::uint64_t frames_ = 0;
    std::uint64_t read_us_ = 0;
    std::uint64_t prep_us_ = 0;
    std::uint64_t vision_us_ = 0;
    std::uint64_t control_us_ = 0;
    std::uint64_t total_us_ = 0;
    std::uint64_t draw_us_ = 0;
    std::uint64_t show_us_ = 0;
    std::uint64_t maximum_vision_us_ = 0;
    std::uint64_t maximum_show_us_ = 0;
    std::uint64_t detect_ok_ = 0;
    std::uint64_t valid_ = 0;
    std::uint64_t roi_ = 0;
    std::uint64_t roi_exact_used_ = 0;
    std::uint64_t roi_fallback_attempted_ = 0;
    std::uint64_t roi_fallback_used_ = 0;
    std::uint64_t global_ = 0;
    std::uint64_t low_global_attempted_ = 0;
    std::uint64_t low_global_candidate_ = 0;
    std::uint64_t low_global_used_ = 0;
    std::uint64_t native_global_attempted_ = 0;
    std::uint64_t native_global_candidate_ = 0;
    std::uint64_t native_global_used_ = 0;
    std::uint64_t recover_ = 0;
    std::uint64_t hold_ = 0;
    std::uint64_t lost_ = 0;
    std::uint64_t consecutive_misses_ = 0;
    std::uint64_t maximum_miss_streak_ = 0;
    std::uint64_t display_submitted_ = 0;
    std::uint64_t display_shown_ = 0;
    std::uint64_t display_dropped_ = 0;
    std::uint64_t read_failures_ = 0;
    std::uint64_t wall_window_start_us_ = 0;
    std::uint64_t wall_window_end_us_ = 0;
};

} // namespace rectcam
