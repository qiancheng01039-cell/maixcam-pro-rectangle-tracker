#include "control.hpp"

// 本文件把视觉观测转换为安全的云台命令，并维护到小车主控的 UART1 通信。
// 对零基础读者，可把它分成三层：
// 1. 数学层：Kalman/EMA 过滤像素抖动，PD 和速度前馈算出期望 RPM；
// 2. 约束层：动态死区、限速、减速、反向保护和 240 RPM/s 斜率；
// 3. 通信层：后台线程编码 Yaw/Pitch 帧，100/300 ms 看门狗负责自动停车。
// 任何异常都优先“停止电机”，而不是为了继续运行吞掉错误。

#include "maix_err.hpp"
#include "maix_pinmap.hpp"
#include "maix_uart.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <deque>
#include <exception>
#include <iomanip>
#include <iostream>
#include <limits>
#include <mutex>
#include <sstream>
#include <thread>
#include <utility>

namespace rectcam {
namespace {

std::uint32_t elapsed_ms(std::uint32_t now, std::uint32_t then) noexcept
{
    return now - then;
}

void log_m0_error(const std::string &message)
{
    std::cerr << "[M0] " << message << std::endl;
}

// 查表函数从上到下寻找第一个超过阈值的档位。配置表必须按阈值从大到小排列。
template <std::size_t N>
int integer_table_lookup(
    const std::array<config::IntegerEntry, N> &table,
    double value)
{
    for (const auto &entry : table) {
        if (value > entry.threshold) {
            return entry.value;
        }
    }
    return table.back().value;
}

template <std::size_t N>
double scale_table_lookup(
    const std::array<config::ScaleEntry, N> &table,
    double value)
{
    if (value <= 0.0) {
        return table.back().scale;
    }
    for (const auto &entry : table) {
        if (value > entry.threshold) {
            return entry.scale;
        }
    }
    return table.back().scale;
}

// 一维“位置+速度”Kalman 滤波器。x_ 是位置，v_ 是速度，p** 是估计不确定度。
// predict 用经过时间推测下一状态；update 用真实测量纠正。相比简单平均，它既能
// 平滑噪声，又保留运动趋势，便于短暂漏检时继续预测。
class Kalman1D {
public:
    Kalman1D(double process_noise, double measurement_noise)
        : q_(process_noise), r_(measurement_noise)
    {
        reset();
    }

    void reset()
    {
        x_ = 0.0;
        v_ = 0.0;
        p00_ = 1.0;
        p01_ = 0.0;
        p10_ = 0.0;
        p11_ = 1.0;
        valid_ = false;
    }

    void predict(double dt)
    {
        x_ += v_ * dt;
        const double p00 = p00_ + dt * (p10_ + p01_ + dt * p11_) + q_;
        const double p01 = p01_ + dt * p11_;
        const double p10 = p10_ + dt * p11_;
        const double p11 = p11_ + q_;
        p00_ = p00;
        p01_ = p01;
        p10_ = p10;
        p11_ = p11;
    }

    void update(double measurement)
    {
        if (!valid_) {
            x_ = measurement;
            v_ = 0.0;
            p00_ = 1.0;
            p01_ = 0.0;
            p10_ = 0.0;
            p11_ = 1.0;
            valid_ = true;
            return;
        }

        const double residual = measurement - x_;
        const double innovation = p00_ + r_;
        const double k0 = p00_ / innovation;
        const double k1 = p10_ / innovation;
        const double old_p00 = p00_;
        const double old_p01 = p01_;

        x_ += k0 * residual;
        v_ += k1 * residual;
        p00_ = (1.0 - k0) * old_p00;
        p01_ = (1.0 - k0) * old_p01;
        p10_ -= k1 * old_p00;
        p11_ -= k1 * old_p01;
    }

    bool valid() const noexcept { return valid_; }
    double position() const noexcept { return x_; }
    double velocity() const noexcept { return v_; }

private:
    double q_;
    double r_;
    double x_ = 0.0;
    double v_ = 0.0;
    double p00_ = 1.0;
    double p01_ = 0.0;
    double p10_ = 0.0;
    double p11_ = 1.0;
    bool valid_ = false;
};

// 按真实时间计算权重的指数滑动平均。帧率波动时仍保持约 12 ms 的相同滤波延迟，
// 不会像固定“每帧权重”那样在 20 FPS 和 60 FPS 下表现完全不同。
class TimeEma {
public:
    explicit TimeEma(double alpha) : alpha_(alpha) {}

    double update(double value, double dt)
    {
        double alpha = alpha_;
        if (dt > 0.0) {
            const double tau =
                std::max(0.001, config::kEmaTimeConstantMs / 1000.0);
            alpha = 1.0 - std::exp(-dt / tau);
        }
        if (!value_.has_value()) {
            value_ = value;
        } else {
            value_ = alpha * value + (1.0 - alpha) * *value_;
        }
        return *value_;
    }

    void reset() { value_.reset(); }

private:
    double alpha_;
    std::optional<double> value_;
};

// 单轴 PD 计算结果。output 是未取整的目标 RPM，active=false 表示误差位于死区内。
struct PdResult {
    double output = 0.0;
    int velocity_limit = 2;
    double deceleration_scale = 1.0;
    bool active = false;
};

// 自适应 PD：P（比例）让误差越大转得越快；D（微分）根据误差变化提前刹车。
// 代码还根据距离、目标速度和过冲历史切换增益，兼顾快速跟随与中心稳定。
class AdaptivePd {
public:
    AdaptivePd(
        double kp,
        double kd,
        double error_half_range,
        double output_limit)
        : base_kp_(kp),
          base_kd_(kd),
          error_half_range_(std::max(1.0, error_half_range)),
          output_limit_(std::max(0.0, output_limit))
    {
        reset();
    }

    void reset()
    {
        kp_ = base_kp_;
        kd_ = base_kd_;
        previous_error_ = 0.0;
        have_previous_ = false;
        sign_history_.clear();
        overshoot_active_ = false;
        oscillation_active_ = false;
        current_deadzone_ = 2;
        current_velocity_limit_ = 2;
        current_deceleration_scale_ = 1.0;
    }

    PdResult compute(
        double error,
        double dt,
        double target_speed,
        double distance_mm,
        double target_velocity,
        double feed_forward_gain)
    {
        detect_overshoot(error);
        current_deadzone_ =
            integer_table_lookup(config::kDeadzoneTable, target_speed);

        const double feed_forward = target_speed >= 1.5
            ? target_velocity * feed_forward_gain
            : 0.0;
        if (std::abs(error) <= current_deadzone_) {
            previous_error_ = 0.0;
            have_previous_ = false;
            return {
                feed_forward,
                current_velocity_limit_,
                current_deceleration_scale_,
                false,
            };
        }

        const double magnitude = std::abs(error);
        double kp = config::kGainTable.back().kp;
        double kd = config::kGainTable.back().kd;
        for (const auto &entry : config::kGainTable) {
            if (magnitude > entry.threshold) {
                kp = entry.kp;
                kd = entry.kd;
                break;
            }
        }
        kp *= scale_table_lookup(config::kDistanceGainTable, distance_mm);

        double velocity_kp = config::kVelocityGainTable.back().kp_scale;
        double velocity_kd = config::kVelocityGainTable.back().kd_scale;
        for (const auto &entry : config::kVelocityGainTable) {
            if (target_speed > entry.threshold) {
                velocity_kp = entry.kp_scale;
                velocity_kd = entry.kd_scale;
                break;
            }
        }
        kp *= velocity_kp;
        kd *= velocity_kd;

        if (oscillation_active_) {
            kp *= config::kOscillationKpScale;
            kd *= config::kOscillationKdScale;
        } else if (overshoot_active_) {
            kp *= config::kOvershootKpScale;
            kd *= config::kOvershootKdScale;
        }

        const double derivative = have_previous_ && dt > 0.0
            ? (error - previous_error_) / dt
            : 0.0;
        previous_error_ = error;
        have_previous_ = true;
        kp_ = kp;
        kd_ = kd;

        current_velocity_limit_ =
            integer_table_lookup(config::kVelocityLimitTable, magnitude);
        const double error_ratio = magnitude / error_half_range_;
        current_deceleration_scale_ =
            scale_table_lookup(config::kDecelerationTable, error_ratio);

        const double output = kp * error + kd * derivative + feed_forward;
        const double limit =
            std::min(output_limit_, static_cast<double>(current_velocity_limit_));
        return {
            std::clamp(output, -limit, limit),
            current_velocity_limit_,
            current_deceleration_scale_,
            true,
        };
    }

private:
    void detect_overshoot(double error)
    {
        const int sign = error > 0.0 ? 1 : (error < 0.0 ? -1 : 0);
        sign_history_.push_back(sign);
        while (sign_history_.size()
               > static_cast<std::size_t>(std::max(1, config::kOvershootWindow))) {
            sign_history_.pop_front();
        }

        int reversals = 0;
        for (std::size_t index = 1; index < sign_history_.size(); ++index) {
            const int previous = sign_history_[index - 1];
            const int current = sign_history_[index];
            if (previous != 0 && current != 0 && previous != current) {
                ++reversals;
            }
        }
        overshoot_active_ = reversals >= config::kOvershootReversals;
        oscillation_active_ = reversals >= config::kOscillationReversals;
    }

    double base_kp_;
    double base_kd_;
    double error_half_range_;
    double output_limit_;
    double kp_ = 0.0;
    double kd_ = 0.0;
    double previous_error_ = 0.0;
    bool have_previous_ = false;
    std::deque<int> sign_history_;
    bool overshoot_active_ = false;
    bool oscillation_active_ = false;
    int current_deadzone_ = 2;
    int current_velocity_limit_ = 2;
    double current_deceleration_scale_ = 1.0;
};

} // namespace

std::uint32_t control_ticks_ms() noexcept
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const auto milliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
    return static_cast<std::uint32_t>(milliseconds);
}

// PImpl（指向实现的指针）把线程、互斥锁和 Maix UART 类型藏在 .cpp 中，使公开头文件
// 更稳定。Impl 同时是共享状态容器：视觉线程写 latest 命令，服务线程读并发送。
struct M0CommandChannel::Impl {
    struct DesiredCommand {
        int yaw_rpm = 0;
        int pitch_rpm = 0;
        bool target_valid = false;
    };

    mutable std::mutex state_mutex;
    mutable std::mutex io_mutex;
    std::condition_variable wake_condition;
    std::condition_variable worker_exit_condition;
    std::thread worker;

    bool ready = false;
    bool source_fault = false;
    DesiredCommand desired{};
    bool have_publish = false;
    std::uint32_t last_publish_ms = 0;
    bool wake_requested = false;
    bool stop_requested = false;
    bool worker_exited = true;
    bool closed = false;
    bool close_result = true;
    std::string worker_error;

    std::unique_ptr<maix::peripheral::uart::UART> uart;
    WriteFunction writer;
    CloseFunction closer;

    bool link_ready = false;
    bool link_fault = false;
    int yaw_rpm = 0;
    int pitch_rpm = 0;
    std::uint32_t last_enable_ms = 0;
    std::uint32_t last_command_ms = 0;
    bool enable_pending = true;
    bool command_pending = true;
    bool safe_sent = false;
    std::uint64_t tx_frames = 0;
    std::uint64_t tx_errors = 0;
    std::uint64_t short_writes = 0;
    std::uint64_t unknown_writes = 0;
    int consecutive_failures = 0;

    void open_hardware()
    {
        std::fprintf(stderr, "[BOOT] uart_pin_a18_begin\n");
        std::fflush(stderr);
        maix::err::check_raise(
            maix::peripheral::pinmap::set_pin_function(
                config::kUartRxPin, config::kUartRxFunction),
            "pinmap failed for A18");
        std::fprintf(stderr, "[BOOT] uart_pin_a18_done\n");
        std::fflush(stderr);
        std::fprintf(stderr, "[BOOT] uart_pin_a19_begin\n");
        std::fflush(stderr);
        maix::err::check_raise(
            maix::peripheral::pinmap::set_pin_function(
                config::kUartTxPin, config::kUartTxFunction),
            "pinmap failed for A19");
        std::fprintf(stderr, "[BOOT] uart_pin_a19_done\n");
        std::fflush(stderr);
        std::fprintf(stderr, "[BOOT] uart_device_open_begin\n");
        std::fflush(stderr);
        uart = std::make_unique<maix::peripheral::uart::UART>(
            config::kUartPort,
            config::kUartBaudrate,
            maix::peripheral::uart::BITS_8,
            maix::peripheral::uart::PARITY_NONE,
            maix::peripheral::uart::STOP_1,
            maix::peripheral::uart::FLOW_CTRL_NONE);
        std::fprintf(stderr, "[BOOT] uart_device_open_done\n");
        std::fflush(stderr);
    }

    int write_bytes(const std::uint8_t *data, int length)
    {
        if (writer) {
            return writer(data, length);
        }
        if (!uart || !uart->is_open()) {
            return -1;
        }
        return uart->write(data, length);
    }

    template <std::size_t N>
    bool write_frame(const std::array<std::uint8_t, N> &frame)
    {
        int written = -1;
        try {
            written = write_bytes(frame.data(), static_cast<int>(frame.size()));
        } catch (const std::exception &exception) {
            ++tx_errors;
            log_m0_error(
                std::string("UART write failed: ") + exception.what());
            return false;
        } catch (...) {
            ++tx_errors;
            log_m0_error("UART write failed: unknown exception");
            return false;
        }

        if (written != static_cast<int>(frame.size())) {
            ++tx_errors;
            std::ostringstream message;
            if (written >= 0 && written < static_cast<int>(frame.size())) {
                ++short_writes;
                message << "short UART write: " << written << '/'
                        << frame.size();
            } else {
                ++unknown_writes;
                message << "invalid UART write result: " << written
                        << " for " << frame.size() << " byte frame";
            }
            log_m0_error(message.str());
            return false;
        }
        ++tx_frames;
        return true;
    }

    bool send_enable_both(bool enable, std::uint32_t now)
    {
        const bool yaw_ok = write_frame(
            M0CommandChannel::enable_frame(config::kYawAddress, enable));
        const bool pitch_ok = write_frame(
            M0CommandChannel::enable_frame(config::kPitchAddress, enable));
        const bool ok = yaw_ok && pitch_ok;
        enable_pending = !ok;
        if (ok) {
            last_enable_ms = now;
        }
        return ok;
    }

    bool send_axis(std::uint8_t address, int signed_rpm)
    {
        if (signed_rpm == 0) {
            return write_frame(M0CommandChannel::stop_frame(address));
        }
        return write_frame(
            M0CommandChannel::velocity_frame(address, signed_rpm));
    }

    bool send_commands(std::uint32_t now)
    {
        const bool yaw_ok = send_axis(config::kYawAddress, yaw_rpm);
        const bool pitch_ok = send_axis(config::kPitchAddress, pitch_rpm);
        const bool ok = yaw_ok && pitch_ok;
        command_pending = !ok;
        if (ok) {
            last_command_ms = now;
        }
        return ok;
    }

    bool enter_safe(std::uint32_t now, bool force)
    {
        yaw_rpm = 0;
        pitch_rpm = 0;
        if (safe_sent && !force) {
            return true;
        }
        const bool stopped = send_commands(now);
        const bool disabled = send_enable_both(false, now);
        safe_sent = stopped && disabled;
        return safe_sent;
    }

    bool force_safe_link(std::uint32_t now)
    {
        link_ready = false;
        link_fault = true;
        return enter_safe(now, true);
    }

    bool service_link(
        bool next_ready,
        bool next_fault,
        std::uint32_t now)
    {
        const bool was_active = link_ready && !link_fault;
        link_ready = next_ready;
        link_fault = next_fault;
        const bool active = link_ready && !link_fault;
        if (!active) {
            return enter_safe(now, false);
        }
        if (!was_active) {
            safe_sent = false;
            const bool enabled = send_enable_both(true, now);
            const bool commanded = send_commands(now);
            return enabled && commanded;
        }

        bool ok = true;
        if (enable_pending
            || elapsed_ms(now, last_enable_ms)
                >= static_cast<std::uint32_t>(config::kEnableRefreshMs)) {
            ok = send_enable_both(true, now) && ok;
        }
        if (command_pending
            || elapsed_ms(now, last_command_ms)
                >= static_cast<std::uint32_t>(config::kCommandRefreshMs)) {
            ok = send_commands(now) && ok;
        }
        return ok;
    }

    bool set_command_link(
        int next_yaw,
        int next_pitch,
        bool target_valid,
        std::uint32_t now)
    {
        const int limit = config::kRawMaximumRpm;
        next_yaw = target_valid ? std::clamp(next_yaw, -limit, limit) : 0;
        next_pitch = target_valid ? std::clamp(next_pitch, -limit, limit) : 0;
        const bool changed = next_yaw != yaw_rpm || next_pitch != pitch_rpm;
        yaw_rpm = next_yaw;
        pitch_rpm = next_pitch;

        if (!link_ready || link_fault) {
            return enter_safe(now, false);
        }
        if (changed || command_pending
            || elapsed_ms(now, last_command_ms)
                >= static_cast<std::uint32_t>(config::kCommandRefreshMs)) {
            return send_commands(now);
        }
        return true;
    }

    bool record_service_result(bool ok)
    {
        if (ok) {
            consecutive_failures = 0;
            return true;
        }
        ++consecutive_failures;
        if (consecutive_failures
            >= std::max(1, config::kMaximumConsecutiveTxFailures)) {
            std::ostringstream message;
            message << "M0 UART failed " << consecutive_failures
                    << " consecutive service cycles";
            throw CommunicationError(message.str());
        }
        return false;
    }

    bool service_once(std::uint32_t now)
    {
        bool next_ready = false;
        bool next_fault = false;
        DesiredCommand next_command{};
        bool next_have_publish = false;
        std::uint32_t next_last_publish = 0;
        {
            std::lock_guard<std::mutex> state_lock(state_mutex);
            if (closed) {
                throw CommunicationError("M0 command channel is closed");
            }
            next_ready = ready;
            next_fault = source_fault;
            next_command = desired;
            next_have_publish = have_publish;
            next_last_publish = last_publish_ms;
        }

        std::lock_guard<std::mutex> io_lock(io_mutex);
        const std::uint32_t age = next_have_publish
            ? elapsed_ms(now, next_last_publish)
            : std::numeric_limits<std::uint32_t>::max();
        bool ok = false;
        if (!next_ready || next_fault || !next_have_publish
            || age >= static_cast<std::uint32_t>(
                config::kSourceDisableTimeoutMs)) {
            ok = service_link(false, true, now);
        } else {
            if (age >= static_cast<std::uint32_t>(
                    config::kSourceStopTimeoutMs)) {
                next_command = {};
            }
            const bool link_was_active = link_ready && !link_fault;
            bool command_ok = false;
            bool service_ok = false;
            if (link_was_active) {
                command_ok = set_command_link(
                    next_command.yaw_rpm,
                    next_command.pitch_rpm,
                    next_command.target_valid,
                    now);
                service_ok = service_link(true, false, now);
            } else {
                service_ok = service_link(true, false, now);
                command_ok = set_command_link(
                    next_command.yaw_rpm,
                    next_command.pitch_rpm,
                    next_command.target_valid,
                    now);
            }
            ok = service_ok && command_ok;
        }
        return record_service_result(ok);
    }

    void worker_loop()
    {
        try {
            while (true) {
                {
                    std::unique_lock<std::mutex> lock(state_mutex);
                    wake_condition.wait_for(
                        lock,
                        std::chrono::milliseconds(
                            std::max(1, config::kUartServiceIntervalMs)),
                        [this] { return wake_requested || stop_requested; });
                    if (stop_requested) {
                        break;
                    }
                    wake_requested = false;
                }
                service_once(control_ticks_ms());
            }
        } catch (const std::exception &exception) {
            {
                std::lock_guard<std::mutex> lock(state_mutex);
                worker_error = exception.what();
            }
            std::lock_guard<std::mutex> io_lock(io_mutex);
            try {
                force_safe_link(control_ticks_ms());
            } catch (...) {
            }
        } catch (...) {
            {
                std::lock_guard<std::mutex> lock(state_mutex);
                worker_error = "unknown worker exception";
            }
            std::lock_guard<std::mutex> io_lock(io_mutex);
            try {
                force_safe_link(control_ticks_ms());
            } catch (...) {
            }
        }
        {
            std::lock_guard<std::mutex> lock(state_mutex);
            worker_exited = true;
        }
        worker_exit_condition.notify_all();
    }

    bool retry_safe_locked(std::uint32_t now)
    {
        for (int attempt = 0; attempt < std::max(1, config::kSafeRetries);
             ++attempt) {
            if (force_safe_link(now)) {
                return true;
            }
        }
        return false;
    }

    bool close_transport() noexcept
    {
        bool ok = true;
        if (closer) {
            try {
                closer();
            } catch (const std::exception &exception) {
                log_m0_error(
                    std::string("UART close failed: ") + exception.what());
                ok = false;
            } catch (...) {
                log_m0_error("UART close failed: unknown exception");
                ok = false;
            }
        }
        if (uart) {
            try {
                maix::err::check_raise(
                    uart->close(), "UART close returned an error");
            } catch (const std::exception &exception) {
                log_m0_error(
                    std::string("UART close failed: ") + exception.what());
                ok = false;
            } catch (...) {
                log_m0_error("UART close failed: unknown exception");
                ok = false;
            }
        }
        uart.reset();
        return ok;
    }
};

// 协议帧是与小车主控约定的固定字节序列。字段位置和校验字节不能凭感觉修改；
// 主机黄金帧测试会逐字节比较，确保重构后仍与 e25 通信格式一致。
M0CommandChannel::EnableFrame M0CommandChannel::enable_frame(
    std::uint8_t address,
    bool enable)
{
    return EnableFrame{{
        address,
        0xF3,
        0xAB,
        static_cast<std::uint8_t>(enable ? 0x01 : 0x00),
        0x00,
        config::kFrameChecksum,
    }};
}

M0CommandChannel::StopFrame M0CommandChannel::stop_frame(
    std::uint8_t address)
{
    return StopFrame{{
        address,
        0xFE,
        0x98,
        0x00,
        config::kFrameChecksum,
    }};
}

M0CommandChannel::VelocityFrame M0CommandChannel::velocity_frame(
    std::uint8_t address,
    int signed_rpm)
{
    const int rpm = std::clamp(
        signed_rpm,
        -config::kRawMaximumRpm,
        config::kRawMaximumRpm);
    const std::uint16_t speed = static_cast<std::uint16_t>(std::abs(rpm));
    return VelocityFrame{{
        address,
        0xF6,
        static_cast<std::uint8_t>(rpm >= 0 ? 0x00 : 0x01),
        static_cast<std::uint8_t>((speed >> 8) & 0xFF),
        static_cast<std::uint8_t>(speed & 0xFF),
        static_cast<std::uint8_t>(config::kRawAcceleration & 0xFF),
        0x00,
        config::kFrameChecksum,
    }};
}

M0CommandChannel::M0CommandChannel() : impl_(std::make_unique<Impl>())
{
    try {
        std::fprintf(stderr, "[BOOT] uart_open_begin\n");
        std::fflush(stderr);
        impl_->open_hardware();
        std::fprintf(stderr, "[BOOT] uart_open_done\n");
        std::fflush(stderr);
        std::fprintf(stderr, "[BOOT] uart_initial_safe_begin\n");
        std::fflush(stderr);
        if (!force_safe()) {
            std::lock_guard<std::mutex> io_lock(impl_->io_mutex);
            impl_->retry_safe_locked(control_ticks_ms());
            impl_->close_transport();
            throw CommunicationError("initial STOP/DISABLE write failed");
        }
        std::fprintf(stderr, "[BOOT] uart_initial_safe_done\n");
        std::fflush(stderr);
        std::fprintf(stderr, "[BOOT] uart_worker_start_begin\n");
        std::fflush(stderr);
        start();
        std::fprintf(stderr, "[BOOT] uart_worker_start_done\n");
        std::fflush(stderr);
    } catch (const CommunicationError &) {
        impl_->close_transport();
        throw;
    } catch (const std::exception &exception) {
        impl_->close_transport();
        throw CommunicationError(
            std::string("UART1 initialization failed: ") + exception.what());
    } catch (...) {
        impl_->close_transport();
        throw CommunicationError("UART1 initialization failed: unknown exception");
    }

    std::cout << "[INFO] M0 UART1 " << config::kUartPort << " @ "
              << config::kUartBaudrate << "; " << config::kUartRxPin
              << "=RX, " << config::kUartTxPin << "=TX" << std::endl;
}

M0CommandChannel::M0CommandChannel(
    WriteFunction writer,
    CloseFunction closer,
    bool start_worker)
    : impl_(std::make_unique<Impl>())
{
    if (!writer) {
        throw std::invalid_argument("M0 writer must be callable");
    }
    impl_->writer = std::move(writer);
    impl_->closer = std::move(closer);
    if (!force_safe()) {
        std::lock_guard<std::mutex> io_lock(impl_->io_mutex);
        impl_->retry_safe_locked(control_ticks_ms());
        impl_->close_transport();
        throw CommunicationError("initial STOP/DISABLE write failed");
    }
    if (start_worker) {
        try {
            start();
        } catch (...) {
            std::lock_guard<std::mutex> io_lock(impl_->io_mutex);
            impl_->retry_safe_locked(control_ticks_ms());
            impl_->close_transport();
            throw;
        }
    }
}

M0CommandChannel::~M0CommandChannel()
{
    close();
}

void M0CommandChannel::start()
{
    std::lock_guard<std::mutex> lock(impl_->state_mutex);
    if (impl_->closed) {
        throw CommunicationError("M0 command channel is closed");
    }
    if (impl_->worker.joinable()) {
        return;
    }
    impl_->stop_requested = false;
    impl_->worker_exited = false;
    impl_->wake_requested = true;
    try {
        Impl *const state = impl_.get();
        impl_->worker = std::thread([state] { state->worker_loop(); });
    } catch (const std::exception &exception) {
        impl_->worker_exited = true;
        throw CommunicationError(
            std::string("M0 UART service thread could not start: ")
            + exception.what());
    }
}

void M0CommandChannel::arm()
{
    {
        std::lock_guard<std::mutex> lock(impl_->state_mutex);
        if (impl_->closed) {
            throw CommunicationError("M0 command channel is closed");
        }
        impl_->ready = true;
        impl_->source_fault = false;
        impl_->wake_requested = true;
    }
    impl_->wake_condition.notify_one();
}

void M0CommandChannel::publish(
    int yaw_rpm,
    int pitch_rpm,
    bool target_valid,
    std::uint32_t now_ms)
{
    {
        std::lock_guard<std::mutex> lock(impl_->state_mutex);
        if (impl_->closed) {
            throw CommunicationError("M0 command channel is closed");
        }
        impl_->desired = {yaw_rpm, pitch_rpm, target_valid};
        impl_->last_publish_ms = now_ms;
        impl_->have_publish = true;
        impl_->wake_requested = true;
    }
    impl_->wake_condition.notify_one();
}

void M0CommandChannel::set_fault(bool fault)
{
    {
        std::lock_guard<std::mutex> lock(impl_->state_mutex);
        if (impl_->closed) {
            throw CommunicationError("M0 command channel is closed");
        }
        impl_->source_fault = fault;
        impl_->wake_requested = true;
    }
    impl_->wake_condition.notify_one();
}

bool M0CommandChannel::service_once(std::uint32_t now_ms)
{
    return impl_->service_once(now_ms);
}

bool M0CommandChannel::force_safe(std::uint32_t now_ms)
{
    std::lock_guard<std::mutex> io_lock(impl_->io_mutex);
    return impl_->force_safe_link(now_ms);
}

void M0CommandChannel::ensure_healthy() const
{
    std::string error;
    {
        std::lock_guard<std::mutex> lock(impl_->state_mutex);
        error = impl_->worker_error;
    }
    if (!error.empty()) {
        throw CommunicationError("M0 UART service thread failed: " + error);
    }
}

std::string M0CommandChannel::summary() const
{
    std::lock_guard<std::mutex> io_lock(impl_->io_mutex);
    std::ostringstream output;
    output << "READY=" << (impl_->link_ready && !impl_->link_fault ? 1 : 0)
           << " YRPM=" << impl_->yaw_rpm
           << " PRPM=" << impl_->pitch_rpm
           << " TX=" << impl_->tx_frames
           << " TXE=" << impl_->tx_errors
           << " SHORT=" << impl_->short_writes
           << " UNKNOWN=" << impl_->unknown_writes;
    return output.str();
}

bool M0CommandChannel::close() noexcept
{
    if (!impl_) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(impl_->state_mutex);
        if (impl_->closed) {
            return impl_->close_result;
        }
        impl_->closed = true;
        impl_->ready = false;
        impl_->source_fault = true;
        impl_->desired = {};
        impl_->stop_requested = true;
        impl_->wake_requested = true;
    }
    impl_->wake_condition.notify_one();

    bool ok = true;
    if (impl_->worker.joinable()) {
        bool worker_stopped = false;
        {
            std::unique_lock<std::mutex> lock(impl_->state_mutex);
            worker_stopped = impl_->worker_exit_condition.wait_for(
                lock,
                std::chrono::seconds(1),
                [this] { return impl_->worker_exited; });
        }
        if (!worker_stopped) {
            log_m0_error(
                "UART service thread did not stop within 1 second; "
                "leaving its UART state intact");
            impl_->worker.detach();
            impl_->close_result = false;
            (void)impl_.release();
            return false;
        }
        try {
            impl_->worker.join();
        } catch (const std::exception &exception) {
            log_m0_error(
                std::string("UART service thread join failed: ")
                + exception.what());
            ok = false;
        } catch (...) {
            log_m0_error("UART service thread join failed: unknown exception");
            ok = false;
        }
    }

    bool safe = false;
    {
        std::lock_guard<std::mutex> io_lock(impl_->io_mutex);
        safe = impl_->retry_safe_locked(control_ticks_ms());
        if (!safe) {
            log_m0_error("STOP/DISABLE could not be confirmed locally");
        }
    }
    ok = impl_->close_transport() && ok && safe;
    impl_->close_result = ok;
    return ok;
}

const char *control_state_name(ControlState state) noexcept
{
    switch (state) {
    case ControlState::kTrack:
        return "TRACK";
    case ControlState::kPredict:
        return "PREDICT";
    case ControlState::kStop:
        return "STOP";
    case ControlState::kLost:
        return "LOST";
    case ControlState::kSafe:
    default:
        return "SAFE";
    }
}

struct GimbalController::Impl {
    Impl(
        std::shared_ptr<M0CommandChannel> next_channel,
        int next_image_width,
        int next_image_height)
        : channel(std::move(next_channel)),
          image_width(next_image_width),
          image_height(next_image_height),
          kalman_x(
              config::kKalmanProcessNoise,
              config::kKalmanMeasurementNoise),
          kalman_y(
              config::kKalmanProcessNoise,
              config::kKalmanMeasurementNoise),
          ema_x(config::kEmaAlpha),
          ema_y(config::kEmaAlpha),
          pd_pan(
              config::kPanPdKp,
              config::kPanPdKd,
              config::kControlWidth / 2.0,
              config::kPanMaximumRpm),
          pd_tilt(
              config::kTiltPdKp,
              config::kTiltPdKd,
              config::kControlHeight / 2.0,
              config::kTiltMaximumRpm)
    {
        if (!channel) {
            throw std::invalid_argument("M0 command channel is required");
        }
        if (image_width <= 0 || image_height <= 0) {
            throw std::invalid_argument("control image dimensions must be positive");
        }
    }

    double next_dt(std::uint32_t now)
    {
        double dt = 0.033;
        if (have_last_update) {
            dt = elapsed_ms(now, last_update_ms) / 1000.0;
            dt = std::clamp(dt, 0.01, 0.2);
        }
        have_last_update = true;
        last_update_ms = now;
        return dt;
    }

    void reset_filters()
    {
        kalman_x.reset();
        kalman_y.reset();
        ema_x.reset();
        ema_y.reset();
        pd_pan.reset();
        pd_tilt.reset();
        have_last_measurement = false;
        last_yaw_rpm.reset();
        last_pitch_rpm.reset();
        have_last_observation = false;
    }

    int axis_setpoint(
        double pd_output,
        int velocity_limit,
        double deceleration_scale,
        bool active,
        std::optional<int> previous,
        int axis_limit,
        int direction_sign,
        double dt) const
    {
        const double maximum_magnitude = std::min(
            static_cast<double>(velocity_limit),
            static_cast<double>(axis_limit));
        double magnitude = std::min(
            std::abs(pd_output) * deceleration_scale,
            maximum_magnitude);
        if (active &&
            std::abs(pd_output) > std::numeric_limits<double>::epsilon() &&
            maximum_magnitude > 0.0) {
            magnitude = std::max(
                magnitude,
                std::min(maximum_magnitude,
                         static_cast<double>(config::kMinimumActiveRpm)));
        }
        const double bounded_magnitude = std::min({
            magnitude,
            static_cast<double>(velocity_limit),
            static_cast<double>(axis_limit),
        });
        int desired = GimbalController::bankers_round(bounded_magnitude);
        desired = std::clamp(desired, 0, axis_limit);
        if (pd_output < 0.0) {
            desired = -desired;
        }
        if (direction_sign < 0) {
            desired = -desired;
        }
        return GimbalController::slew_signed_rpm(
            desired, previous, axis_limit, dt);
    }

    void publish_control(
        double control_x,
        double control_y,
        double distance_mm,
        double dt,
        std::uint32_t now,
        ControlState state)
    {
        const double velocity_x = kalman_x.velocity();
        const double velocity_y = kalman_y.velocity();
        const double target_speed = std::hypot(velocity_x, velocity_y);
        const cv::Point aim = GimbalController::laser_position(distance_mm);
        const double error_x = control_x - aim.x;
        const double error_y = control_y - aim.y;

        const PdResult pan = pd_pan.compute(
            error_x,
            dt,
            target_speed,
            distance_mm,
            velocity_x,
            config::kVelocityFeedForwardPan);
        const PdResult tilt = pd_tilt.compute(
            error_y,
            dt,
            target_speed,
            distance_mm,
            velocity_y,
            config::kVelocityFeedForwardTilt);

        const int yaw = axis_setpoint(
            pan.output,
            pan.velocity_limit,
            pan.deceleration_scale,
            pan.active,
            last_yaw_rpm,
            config::kPanMaximumRpm,
            config::kPanDirectionSign,
            dt);
        const int pitch = axis_setpoint(
            tilt.output,
            tilt.velocity_limit,
            tilt.deceleration_scale,
            tilt.active,
            last_pitch_rpm,
            config::kTiltMaximumRpm,
            config::kTiltDirectionSign,
            dt);
        last_yaw_rpm = yaw;
        last_pitch_rpm = pitch;

        current.state = state;
        current.aim_x = aim.x;
        current.aim_y = aim.y;
        current.error_x = GimbalController::bankers_round(error_x);
        current.error_y = GimbalController::bankers_round(error_y);
        current.yaw_rpm = yaw;
        current.pitch_rpm = pitch;
        current.distance_mm = distance_mm;
        channel->publish(yaw, pitch, true, now);
    }

    void force_stop_locked(std::uint32_t now, bool reset)
    {
        channel->publish(0, 0, false, now);
        current.yaw_rpm = 0;
        current.pitch_rpm = 0;
        current.error_x = 0;
        current.error_y = 0;
        current.state = ControlState::kSafe;
        if (reset) {
            reset_filters();
        }
    }

    std::shared_ptr<M0CommandChannel> channel;
    int image_width;
    int image_height;
    mutable std::mutex mutex;
    Kalman1D kalman_x;
    Kalman1D kalman_y;
    TimeEma ema_x;
    TimeEma ema_y;
    AdaptivePd pd_pan;
    AdaptivePd pd_tilt;
    bool have_last_update = false;
    std::uint32_t last_update_ms = 0;
    bool have_last_measurement = false;
    std::uint32_t last_measurement_ms = 0;
    double last_distance_mm = 800.0;
    std::optional<int> last_yaw_rpm;
    std::optional<int> last_pitch_rpm;
    bool have_last_observation = false;
    MappedObservation last_observation{};
    ControlSnapshot current{};
    bool closed = false;
    bool close_result = true;
};

GimbalController::GimbalController(int image_width, int image_height)
    : GimbalController(
        std::make_shared<M0CommandChannel>(), image_width, image_height)
{
}

GimbalController::GimbalController(
    std::shared_ptr<M0CommandChannel> channel,
    int image_width,
    int image_height)
    : impl_(std::make_unique<Impl>(
        std::move(channel), image_width, image_height))
{
}

GimbalController::~GimbalController()
{
    close();
}

void GimbalController::arm()
{
    impl_->channel->arm();
}

// 将相机 320x192 坐标线性映射到控制 320x240 坐标。中心点和面积都要缩放，
// 否则距离模型与激光补偿会使用不同坐标尺度。
MappedObservation GimbalController::map_observation(
    const Observation &observation) const
{
    const double scale_x =
        static_cast<double>(config::kControlWidth) / impl_->image_width;
    const double scale_y =
        static_cast<double>(config::kControlHeight) / impl_->image_height;
    return {
        observation.center.x * scale_x,
        observation.center.y * scale_y,
        observation.polygon_area * scale_x * scale_y,
    };
}

// 根据参考面积/距离执行平方根反比估计，并钳位到已标定的 500..1500 mm 范围。
double GimbalController::estimate_distance(double mapped_area)
{
    if (mapped_area <= 0.0) {
        return -1.0;
    }
    const double distance = config::kReferenceDistanceMm
        * std::sqrt(config::kReferenceAreaPixels / mapped_area);
    return std::clamp(
        distance,
        config::kMinimumDistanceMm,
        config::kMaximumDistanceMm);
}

cv::Point GimbalController::laser_position(double distance_mm)
{
    const double distance = std::clamp(
        distance_mm,
        config::kMinimumDistanceMm,
        config::kMaximumDistanceMm);
    const double span =
        config::kMaximumDistanceMm - config::kMinimumDistanceMm;
    const double y = config::kLaserYAtMinimumDistance
        + (distance - config::kMinimumDistanceMm)
            * (config::kLaserYAtMaximumDistance
               - config::kLaserYAtMinimumDistance)
            / span;
    return cv::Point(config::kLaserX, static_cast<int>(y));
}

int GimbalController::bankers_round(double value)
{
    if (!std::isfinite(value)) {
        return 0;
    }
    const double lower_value = std::floor(value);
    const double fraction = value - lower_value;
    double rounded = lower_value;
    if (fraction > 0.5) {
        rounded = lower_value + 1.0;
    } else if (fraction == 0.5) {
        const auto lower = static_cast<long long>(lower_value);
        rounded = lower % 2 == 0 ? lower_value : lower_value + 1.0;
    }
    if (rounded > std::numeric_limits<int>::max()) {
        return std::numeric_limits<int>::max();
    }
    if (rounded < std::numeric_limits<int>::min()) {
        return std::numeric_limits<int>::min();
    }
    return static_cast<int>(rounded);
}

// 斜率限制把“本次想要的 RPM”变成“本周期允许到达的 RPM”。反向运动必须先减到
// 接近零再换方向，避免齿隙冲击和云台因命令瞬时翻转而抖动。
int GimbalController::slew_signed_rpm(
    int desired,
    std::optional<int> previous,
    int axis_limit,
    double dt_seconds)
{
    axis_limit = std::max(0, axis_limit);
    desired = std::clamp(desired, -axis_limit, axis_limit);
    int previous_value = previous.value_or(0);
    int maximum_change = 0;
    const int rate_step = std::max(
        1,
        bankers_round(config::kMotorSlewRpmPerSecond * dt_seconds));
    if (!previous.has_value() || previous_value == 0) {
        previous_value = 0;
        maximum_change = std::min(
            std::max(1, config::kMotorReversalEntryRpm), rate_step);
    } else {
        maximum_change = rate_step;
        if ((previous_value > 0 && desired < 0)
            || (previous_value < 0 && desired > 0)) {
            desired = 0;
        }
    }

    const int difference = desired - previous_value;
    if (difference > maximum_change) {
        desired = previous_value + maximum_change;
    } else if (difference < -maximum_change) {
        desired = previous_value - maximum_change;
    }
    desired = std::clamp(desired, -axis_limit, axis_limit);
    if (desired != 0) {
        const int minimum_active = std::min(
            axis_limit,
            std::max(1, config::kMinimumActiveRpm));
        if (std::abs(desired) < minimum_active) {
            desired = desired < 0 ? -minimum_active : minimum_active;
        }
    }
    return desired;
}

// 控制器每个视觉帧调用一次：
// - OK：用真实中心更新 Kalman/EMA，计算误差和转速；
// - HOLD：不注入伪测量，只用已有速度预测，最长 160 ms；
// - LOST：立即发布零转速，超过 500 ms 后重置滤波器。
// 最终转速还会经过死区、前馈、限速、减速和斜率限制，然后交给通信后台线程。
void GimbalController::update(
    const Observation &observation,
    VisualStatus visual_status,
    std::uint32_t now_ms)
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->closed) {
        throw CommunicationError("gimbal controller is closed");
    }
    const double dt = impl_->next_dt(now_ms);

    if (observation.valid && visual_status == VisualStatus::kOk) {
        const MappedObservation mapped = map_observation(observation);
        const bool have_gap = impl_->have_last_measurement;
        const std::uint32_t measurement_gap = have_gap
            ? elapsed_ms(now_ms, impl_->last_measurement_ms)
            : 0;
        bool reset_for_jump = false;
        if (impl_->have_last_observation) {
            const double center_jump = std::hypot(
                mapped.x - impl_->last_observation.x,
                mapped.y - impl_->last_observation.y);
            const double jump_limit = config::kReacquireCenterJumpRatio
                * std::hypot(
                    static_cast<double>(config::kControlWidth),
                    static_cast<double>(config::kControlHeight));
            const double area_ratio = impl_->last_observation.area > 0.0
                ? mapped.area / impl_->last_observation.area
                : 1.0;
            reset_for_jump = center_jump > jump_limit
                || area_ratio < config::kReacquireAreaRatioMinimum
                || area_ratio > config::kReacquireAreaRatioMaximum;
        }
        if ((have_gap
                && measurement_gap
                    > static_cast<std::uint32_t>(config::kPredictionHoldMs))
            || reset_for_jump) {
            impl_->reset_filters();
        }

        impl_->kalman_x.predict(dt);
        impl_->kalman_y.predict(dt);
        impl_->kalman_x.update(mapped.x);
        impl_->kalman_y.update(mapped.y);
        const double filtered_x =
            impl_->ema_x.update(impl_->kalman_x.position(), dt);
        const double filtered_y =
            impl_->ema_y.update(impl_->kalman_y.position(), dt);
        const double horizon = config::kPredictionHorizonMs / 1000.0;
        const double predicted_x =
            filtered_x + impl_->kalman_x.velocity() * horizon;
        const double predicted_y =
            filtered_y + impl_->kalman_y.velocity() * horizon;
        const double distance = estimate_distance(mapped.area);

        impl_->last_distance_mm = distance;
        impl_->have_last_measurement = true;
        impl_->last_measurement_ms = now_ms;
        impl_->have_last_observation = true;
        impl_->last_observation = mapped;
        impl_->publish_control(
            predicted_x,
            predicted_y,
            distance,
            dt,
            now_ms,
            ControlState::kTrack);
        return;
    }

    const bool have_held = impl_->have_last_measurement;
    const std::uint32_t held_ms = have_held
        ? elapsed_ms(now_ms, impl_->last_measurement_ms)
        : 0;
    if (visual_status == VisualStatus::kHold && have_held
        && held_ms <= static_cast<std::uint32_t>(config::kPredictionHoldMs)
        && impl_->kalman_x.valid() && impl_->kalman_y.valid()) {
        impl_->kalman_x.predict(dt);
        impl_->kalman_y.predict(dt);
        const double filtered_x =
            impl_->ema_x.update(impl_->kalman_x.position(), dt);
        const double filtered_y =
            impl_->ema_y.update(impl_->kalman_y.position(), dt);
        const double horizon = config::kPredictionHorizonMs / 1000.0;
        impl_->publish_control(
            filtered_x + impl_->kalman_x.velocity() * horizon,
            filtered_y + impl_->kalman_y.velocity() * horizon,
            impl_->last_distance_mm,
            dt,
            now_ms,
            ControlState::kPredict);
        return;
    }

    impl_->channel->publish(0, 0, false, now_ms);
    impl_->current.yaw_rpm = 0;
    impl_->current.pitch_rpm = 0;
    impl_->current.error_x = 0;
    impl_->current.error_y = 0;
    impl_->current.state = visual_status == VisualStatus::kLost
        ? ControlState::kLost
        : ControlState::kStop;
    if (visual_status == VisualStatus::kLost
        || (have_held
            && held_ms
                >= static_cast<std::uint32_t>(config::kControlResetLostMs))) {
        impl_->reset_filters();
    }
}

void GimbalController::set_source_fault(bool fault, std::uint32_t now_ms)
{
    if (fault) {
        impl_->channel->set_fault(true);
        force_stop(now_ms, true);
    } else {
        impl_->channel->arm();
    }
}

void GimbalController::force_stop(std::uint32_t now_ms, bool reset)
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->closed) {
        return;
    }
    impl_->force_stop_locked(now_ms, reset);
}

void GimbalController::ensure_healthy() const
{
    impl_->channel->ensure_healthy();
}

ControlSnapshot GimbalController::snapshot() const
{
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->current;
}

std::string GimbalController::summary() const
{
    const ControlSnapshot value = snapshot();
    std::ostringstream output;
    output << "STATE=" << control_state_name(value.state)
           << " AIM=(" << value.aim_x << ',' << value.aim_y << ')'
           << " ERR=(" << value.error_x << ',' << value.error_y << ')'
           << " RPM=(" << value.yaw_rpm << ',' << value.pitch_rpm << ") D="
           << std::fixed << std::setprecision(0) << value.distance_mm << "mm";
    return output.str();
}

std::string GimbalController::link_summary() const
{
    return impl_->channel->summary();
}

bool GimbalController::close() noexcept
{
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->closed) {
            return impl_->close_result;
        }
        try {
            impl_->force_stop_locked(control_ticks_ms(), true);
        } catch (const std::exception &exception) {
            log_m0_error(
                std::string("controller stop publish failed: ")
                + exception.what());
        } catch (...) {
            log_m0_error("controller stop publish failed: unknown exception");
        }
        impl_->closed = true;
    }
    impl_->close_result = impl_->channel->close();
    return impl_->close_result;
}

} // namespace rectcam
