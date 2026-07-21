#pragma once

#include "config.hpp"
#include "rect_types.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

namespace rectcam {

// 返回设备启动后的毫秒计数。uint32_t 会约 49 天回绕一次，control.cpp 使用无符号
// 减法计算时间差，因此即使跨过回绕点也能得到正确的短时间间隔。
std::uint32_t control_ticks_ms() noexcept;

// 通信相关异常。继承 std::runtime_error 后，上层可统一捕获并进入安全停车流程。
class CommunicationError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// M0CommandChannel 是“视觉板到小车主控”的唯一通信出口。
// 初学者可把它理解成带看门狗的串口管家：视觉线程只发布最新转速，后台线程
// 定期把命令编码为字节帧；视觉卡住时，管家自动依次发送 STOP 和 DISABLE。
class M0CommandChannel final {
public:
    // std::array 是固定长度字节数组。三种类型长度不同，编译器可阻止少发/多发字节。
    using EnableFrame = std::array<std::uint8_t, 6>;
    using StopFrame = std::array<std::uint8_t, 5>;
    using VelocityFrame = std::array<std::uint8_t, 8>;
    using WriteFunction = std::function<int(const std::uint8_t *, int)>;
    using CloseFunction = std::function<void()>;

    // 真机构造函数：配置 A18/A19，打开 /dev/ttyS1（115200、8N1），先发送
    // STOP/DISABLE，再启动独立服务线程。先停后启可避免程序刚启动时电机收到旧命令。
    M0CommandChannel();

    // 测试构造函数：把真实串口写操作替换成调用者提供的函数。这样电脑上没有
    // MaixCAM 硬件也能逐字节检查协议；安全启动行为与真机构造函数完全相同。
    explicit M0CommandChannel(
        WriteFunction writer,
        CloseFunction closer = {},
        bool start_worker = true);

    ~M0CommandChannel();

    M0CommandChannel(const M0CommandChannel &) = delete;
    M0CommandChannel &operator=(const M0CommandChannel &) = delete;
    M0CommandChannel(M0CommandChannel &&) = delete;
    M0CommandChannel &operator=(M0CommandChannel &&) = delete;

    // 以下三个静态函数只负责编码，不访问串口。address 区分 Yaw/Pitch 电机，
    // signed_rpm 的正负表示方向，绝对值表示转速。
    static EnableFrame enable_frame(std::uint8_t address, bool enable);
    static StopFrame stop_frame(std::uint8_t address);
    static VelocityFrame velocity_frame(std::uint8_t address, int signed_rpm);

    // start 启动后台服务；arm 允许发送运动命令；publish 更新“最新目标命令”。
    // publish 不保证立刻写串口，后台线程会按固定周期发送，避免视觉线程被阻塞。
    void start();
    void arm();
    void publish(
        int yaw_rpm,
        int pitch_rpm,
        bool target_valid,
        std::uint32_t now_ms = control_ticks_ms());
    // 上游发现相机或算法异常时调用 set_fault(true)，通信层随后只允许安全帧。
    void set_fault(bool fault = true);

    // service_once 暴露给确定性主机测试。真机中只有后台线程调用；否则两个线程
    // 同时写串口会使多字节协议帧交叉，主控无法正确解析。
    bool service_once(std::uint32_t now_ms = control_ticks_ms());
    bool force_safe(std::uint32_t now_ms = control_ticks_ms());
    void ensure_healthy() const;
    std::string summary() const;

    // close 可重复调用。正常情况先等待线程退出，再补发 STOP/DISABLE。若一秒内线程
    // 仍未退出，就故意保留其状态和串口对象，避免后台线程访问已释放内存；此时最终
    // 停车是否送达无法确认，必须由小车主控自身的通信看门狗兜底。
    bool close() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

enum class ControlState {
    // 尚未 arm 或发生通信故障，禁止运动。
    kSafe,
    // 当前帧有真实视觉测量，滤波器正常更新。
    kTrack,
    // 短暂漏检，根据上一时刻位置和速度继续预测，但最长只有 160 ms。
    kPredict,
    // 已主动下发零转速，仍保持通信在线。
    kStop,
    // 目标丢失且保持时间已过，控制历史将逐步清空。
    kLost,
};

const char *control_state_name(ControlState state) noexcept;

struct MappedObservation {
    // point 已从 320x192 相机坐标映射到 320x240 控制坐标；area 同比例换算。
    double x = 0.0;
    double y = 0.0;
    double area = 0.0;
};

struct ControlSnapshot {
    // 单帧控制结果的只读快照，用于屏幕、日志和测试，不直接拥有电机或线程资源。
    ControlState state = ControlState::kSafe;
    int aim_x = config::kLaserX;
    int aim_y = config::kLaserYAtMinimumDistance;
    int error_x = 0;
    int error_y = 0;
    int yaw_rpm = 0;
    int pitch_rpm = 0;
    double distance_mm = -1.0;
};

// GimbalController 把“矩形在画面中的位置”变成“两个电机该转多少 RPM”。
// 数据顺序：坐标映射 -> 距离/激光位置估计 -> Kalman 与 EMA -> 90 ms 预测
// -> 自适应 PD 与前馈 -> 限速/斜率 -> M0CommandChannel 发布。
class GimbalController final {
public:
    explicit GimbalController(
        int image_width = config::kImageWidth,
        int image_height = config::kImageHeight);
    GimbalController(
        std::shared_ptr<M0CommandChannel> channel,
        int image_width = config::kImageWidth,
        int image_height = config::kImageHeight);
    ~GimbalController();

    GimbalController(const GimbalController &) = delete;
    GimbalController &operator=(const GimbalController &) = delete;
    GimbalController(GimbalController &&) = delete;
    GimbalController &operator=(GimbalController &&) = delete;

    void arm();
    void update(
        const Observation &observation,
        VisualStatus visual_status,
        std::uint32_t now_ms = control_ticks_ms());
    void set_source_fault(
        bool fault,
        std::uint32_t now_ms = control_ticks_ms());
    void force_stop(
        std::uint32_t now_ms = control_ticks_ms(),
        bool reset = true);
    void ensure_healthy() const;

    MappedObservation map_observation(const Observation &observation) const;
    // 面积越小通常表示目标越远，采用 distance ∝ 1/sqrt(area) 的针孔近似。
    // 结果限制在 500..1500 mm；它不是经过 2 m 标定的精密测距仪。
    static double estimate_distance(double mapped_area);
    // 根据估计距离插值激光在画面中的 Y 落点，补偿相机与激光不共轴。
    static cv::Point laser_position(double distance_mm);
    // 银行家舍入：恰好 x.5 时取最近偶数，减少重复舍入造成的方向性偏差。
    static int bankers_round(double value);
    static int slew_signed_rpm(
        int desired,
        std::optional<int> previous,
        int axis_limit,
        double dt_seconds);

    ControlSnapshot snapshot() const;
    std::string summary() const;
    std::string link_summary() const;
    bool close() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rectcam
