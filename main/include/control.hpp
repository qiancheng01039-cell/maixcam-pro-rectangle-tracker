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

std::uint32_t control_ticks_ms() noexcept;

class CommunicationError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class M0CommandChannel final {
public:
    using EnableFrame = std::array<std::uint8_t, 6>;
    using StopFrame = std::array<std::uint8_t, 5>;
    using VelocityFrame = std::array<std::uint8_t, 8>;
    using WriteFunction = std::function<int(const std::uint8_t *, int)>;
    using CloseFunction = std::function<void()>;

    // Configures A18/A19, opens /dev/ttyS1 at 115200 8N1, enters the
    // STOP/DISABLE state, and starts the independent UART service worker.
    M0CommandChannel();

    // Injectable transport used by host-side golden tests. It has the same
    // initial STOP/DISABLE behavior as the hardware constructor.
    explicit M0CommandChannel(
        WriteFunction writer,
        CloseFunction closer = {},
        bool start_worker = true);

    ~M0CommandChannel();

    M0CommandChannel(const M0CommandChannel &) = delete;
    M0CommandChannel &operator=(const M0CommandChannel &) = delete;
    M0CommandChannel(M0CommandChannel &&) = delete;
    M0CommandChannel &operator=(M0CommandChannel &&) = delete;

    static EnableFrame enable_frame(std::uint8_t address, bool enable);
    static StopFrame stop_frame(std::uint8_t address);
    static VelocityFrame velocity_frame(std::uint8_t address, int signed_rpm);

    void start();
    void arm();
    void publish(
        int yaw_rpm,
        int pitch_rpm,
        bool target_valid,
        std::uint32_t now_ms = control_ticks_ms());
    void set_fault(bool fault = true);

    // Exposed for deterministic host tests. Production code only publishes;
    // the worker is the sole caller while it is running.
    bool service_once(std::uint32_t now_ms = control_ticks_ms());
    bool force_safe(std::uint32_t now_ms = control_ticks_ms());
    void ensure_healthy() const;
    std::string summary() const;

    // Idempotent. Normally joins the worker before final STOP/DISABLE writes.
    // If it does not exit within one second, the thread is detached and its
    // state/UART are intentionally leaked to avoid use-after-free; final stop
    // is then unconfirmed and the controller-side watchdog must stop motion.
    bool close() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

enum class ControlState {
    kSafe,
    kTrack,
    kPredict,
    kStop,
    kLost,
};

const char *control_state_name(ControlState state) noexcept;

struct MappedObservation {
    double x = 0.0;
    double y = 0.0;
    double area = 0.0;
};

struct ControlSnapshot {
    ControlState state = ControlState::kSafe;
    int aim_x = config::kLaserX;
    int aim_y = config::kLaserYAtMinimumDistance;
    int error_x = 0;
    int error_y = 0;
    int yaw_rpm = 0;
    int pitch_rpm = 0;
    double distance_mm = -1.0;
};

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
    static double estimate_distance(double mapped_area);
    static cv::Point laser_position(double distance_mm);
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
