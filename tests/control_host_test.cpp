#include <array>

// 控制与通信主机回归。测试把 UART 写入替换为内存记录器，因此可以检查每个协议
// 字节、看门狗时间点和异常返回值，而不会真的让电机转动。任何 FAIL 都表示不能发布。
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "control.hpp"

namespace {

using Bytes = std::vector<std::uint8_t>;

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

std::string bytes_text(const Bytes &bytes)
{
    std::ostringstream output;
    output << std::hex;
    for (std::uint8_t byte : bytes) {
        if (output.tellp() > 0) {
            output << ' ';
        }
        output.width(2);
        output.fill('0');
        output << static_cast<unsigned int>(byte);
    }
    return output.str();
}

template <std::size_t N>
Bytes bytes(const std::array<std::uint8_t, N> &frame)
{
    return Bytes(frame.begin(), frame.end());
}

struct FrameRecorder {
    std::vector<Bytes> frames;
    bool short_writes = false;
    std::optional<int> forced_result{};
    int close_calls = 0;

    int write(const std::uint8_t *data, int length)
    {
        frames.emplace_back(data, data + length);
        if (forced_result.has_value()) {
            return *forced_result;
        }
        return short_writes ? length - 1 : length;
    }

    void clear() { frames.clear(); }
};

void check_frames(
    const std::vector<Bytes> &actual,
    const std::vector<Bytes> &expected,
    const std::string &message)
{
    if (actual == expected) {
        return;
    }
    ++failures;
    std::cerr << "FAIL: " << message << "\n  expected:";
    for (const auto &frame : expected) {
        std::cerr << " [" << bytes_text(frame) << ']';
    }
    std::cerr << "\n  actual:  ";
    for (const auto &frame : actual) {
        std::cerr << " [" << bytes_text(frame) << ']';
    }
    std::cerr << '\n';
}

std::shared_ptr<rectcam::M0CommandChannel> make_channel(FrameRecorder &recorder)
{
    return std::make_shared<rectcam::M0CommandChannel>(
        [&recorder](const std::uint8_t *data, int length) {
            return recorder.write(data, length);
        },
        [&recorder] { ++recorder.close_calls; },
        false);
}

// 场景：给定已知地址和转速。期望：编码结果与小车主控约定的黄金字节完全一致。
void test_protocol_golden_frames()
{
    using Channel = rectcam::M0CommandChannel;
    check(bytes(Channel::enable_frame(0x01, true))
              == Bytes({0x01, 0xF3, 0xAB, 0x01, 0x00, 0x6B}),
          "F3 yaw enable frame matches the vehicle protocol");
    check(bytes(Channel::enable_frame(0x02, false))
              == Bytes({0x02, 0xF3, 0xAB, 0x00, 0x00, 0x6B}),
          "F3 pitch disable frame matches the vehicle protocol");
    check(bytes(Channel::stop_frame(0x01))
              == Bytes({0x01, 0xFE, 0x98, 0x00, 0x6B}),
          "FE yaw STOP frame matches the vehicle protocol");
    check(bytes(Channel::velocity_frame(0x01, 7))
              == Bytes({0x01, 0xF6, 0x00, 0x00, 0x07, 0x0A, 0x00, 0x6B}),
          "F6 positive yaw frame matches the vehicle protocol");
    check(bytes(Channel::velocity_frame(0x02, -5))
              == Bytes({0x02, 0xF6, 0x01, 0x00, 0x05, 0x0A, 0x00, 0x6B}),
          "F6 negative pitch frame matches the vehicle protocol");
}

// 场景：半整数舍入、加减速和反向。期望：无方向偏差且 RPM 每周期不越过斜率限制。
void test_bankers_rounding_and_slew()
{
    using Controller = rectcam::GimbalController;
    check(Controller::bankers_round(0.5) == 0, "0.5 rounds to even zero");
    check(Controller::bankers_round(1.5) == 2, "1.5 rounds to even two");
    check(Controller::bankers_round(2.5) == 2, "2.5 rounds to even two");
    check(Controller::bankers_round(-1.5) == -2,
          "negative half rounds to the even integer");
    check(Controller::bankers_round(-2.5) == -2,
          "negative half tie is symmetric");
    check(Controller::bankers_round(
              std::numeric_limits<double>::infinity()) == 0,
          "non-finite control values fail closed to zero");

    const int reversal = Controller::slew_signed_rpm(-15, 3, 15, 0.1);
    const int entered_negative =
        Controller::slew_signed_rpm(-15, reversal, 15, 0.1);
    check(reversal == 0,
          "a requested direction reversal first decelerates to zero");
    check(entered_negative == -2,
          "the opposite direction starts only after the zero command");
    check(Controller::slew_signed_rpm(20, std::nullopt, 15, 0.1) == 2,
           "first motion is limited by reversal-entry RPM and axis limit");
    check(Controller::slew_signed_rpm(15, 2, 15, 0.02) == 7,
          "240 RPM/s slew permits a five-RPM step at a 20 ms frame interval");
    check(Controller::slew_signed_rpm(-15, 3, 15, 0.01) == 2,
          "short-interval reversal deceleration never emits a 1 RPM command");
    check(Controller::slew_signed_rpm(1, std::nullopt, 15, 0.02) == 2,
          "every non-zero motor command is raised to the 2 RPM floor");
}

// 场景：大/中/小误差及短暂漏检。期望：使用最终 15/12 RPM 参数并只预测 160 ms。
void test_final_control_tuning_and_prediction_hold()
{
    check(rectcam::config::kPanMaximumRpm == 15 &&
              rectcam::config::kTiltMaximumRpm == 12,
          "final yaw and pitch limits are 15 and 12 RPM");
    check(near(rectcam::config::kMotorSlewRpmPerSecond, 240.0) &&
              rectcam::config::kMinimumActiveRpm == 2,
          "final slew and minimum active command match the requested tuning");
    check(near(rectcam::config::kEmaTimeConstantMs, 12.0) &&
              rectcam::config::kPredictionHorizonMs == 90 &&
              rectcam::config::kPredictionHoldMs == 160,
          "filter, prediction horizon, and short-loss hold use final values");
    check(near(rectcam::config::kVelocityFeedForwardPan, 0.08) &&
              near(rectcam::config::kVelocityFeedForwardTilt, 0.08),
          "motion feed-forward is doubled on both axes");
    check(rectcam::config::kDeadzoneTable[0].value == 6 &&
              rectcam::config::kDeadzoneTable[1].value == 3 &&
              rectcam::config::kDeadzoneTable[2].value == 1,
          "dynamic deadzones are reduced for fast, medium, and slow targets");
    check(rectcam::config::kVelocityLimitTable[0].value == 15 &&
              rectcam::config::kVelocityLimitTable[1].value == 12 &&
              rectcam::config::kVelocityLimitTable[2].value == 9 &&
              rectcam::config::kVelocityLimitTable[3].value == 6 &&
              rectcam::config::kVelocityLimitTable[4].value == 3,
          "error-dependent velocity limits expose the higher axis speeds");

    FrameRecorder recorder;
    const auto channel = make_channel(recorder);
    rectcam::GimbalController controller(channel, 320, 192);
    controller.arm();

    rectcam::Observation small_error;
    small_error.valid = true;
    small_error.center = cv::Point2d(162.0, 96.0);
    small_error.polygon_area = 2400.0;
    controller.update(small_error, rectcam::VisualStatus::kOk, 1000);
    const rectcam::ControlSnapshot started = controller.snapshot();
    check(started.state == rectcam::ControlState::kTrack &&
              started.yaw_rpm == 2 && started.pitch_rpm == 0,
          "an error just outside the stationary deadzone starts at 2 RPM");

    const rectcam::Observation missing;
    controller.update(missing, rectcam::VisualStatus::kHold, 1160);
    check(controller.snapshot().state == rectcam::ControlState::kPredict,
          "a 160 ms measurement gap continues predictive following");
    controller.update(missing, rectcam::VisualStatus::kHold, 1161);
    const rectcam::ControlSnapshot stopped = controller.snapshot();
    check(stopped.state == rectcam::ControlState::kStop &&
              stopped.yaw_rpm == 0 && stopped.pitch_rpm == 0,
          "a measurement gap beyond 160 ms stops both axes");
    check(controller.close(), "final tuning controller closes safely");
}

// 场景：不同图像点和矩形面积。期望：坐标、面积、距离及激光 Y 补偿映射正确。
void test_mapping_distance_and_laser()
{
    FrameRecorder recorder;
    const auto channel = make_channel(recorder);
    rectcam::GimbalController controller(channel, 320, 192);

    rectcam::Observation observation;
    observation.valid = true;
    observation.center = cv::Point2d(80.0, 96.0);
    observation.polygon_area = 2400.0;
    const rectcam::MappedObservation mapped =
        controller.map_observation(observation);
    check(near(mapped.x, 80.0) && near(mapped.y, 120.0)
              && near(mapped.area, 3000.0),
          "320x192 observations map exactly into 320x240 control space");

    check(near(rectcam::GimbalController::estimate_distance(3000.0), 1000.0),
          "reference polygon area maps to the reference distance");
    check(near(rectcam::GimbalController::estimate_distance(12000.0), 500.0),
          "distance estimate reaches the configured near clamp");
    check(near(rectcam::GimbalController::estimate_distance(1.0), 1500.0),
          "distance estimate reaches the configured far clamp");
    check(rectcam::GimbalController::estimate_distance(0.0) == -1.0,
          "invalid polygon area reports an invalid distance");
    check(rectcam::GimbalController::laser_position(500.0)
              == cv::Point(160, 110),
          "laser aim uses the near-distance calibration point");
    check(rectcam::GimbalController::laser_position(1000.0)
              == cv::Point(160, 120),
          "laser aim interpolates at the reference distance");
    check(rectcam::GimbalController::laser_position(1500.0)
              == cv::Point(160, 130),
          "laser aim uses the far-distance calibration point");

    check(controller.close(), "mapping test controller closes safely");
    check(recorder.close_calls == 1, "injected UART closer runs once");
}

// 场景：通信对象刚构造。期望：先向两个电机发送 STOP/DISABLE，不允许意外启动。
void test_initial_safe_state()
{
    FrameRecorder recorder;
    auto channel = make_channel(recorder);
    check_frames(
        recorder.frames,
        {
            bytes(rectcam::M0CommandChannel::stop_frame(0x01)),
            bytes(rectcam::M0CommandChannel::stop_frame(0x02)),
            bytes(rectcam::M0CommandChannel::enable_frame(0x01, false)),
            bytes(rectcam::M0CommandChannel::enable_frame(0x02, false)),
        },
        "M0 construction synchronously sends yaw/pitch STOP then DISABLE");
    check(channel->summary().find("READY=0") != std::string::npos,
          "M0 starts with the link unarmed");
    check(channel->close(), "initial-safe channel closes safely");
}

// 场景：视觉不再发布新命令。期望：100 ms 发送 STOP，300 ms 发送 DISABLE。
void test_source_watchdogs()
{
    FrameRecorder recorder;
    auto channel = make_channel(recorder);
    recorder.clear();

    channel->arm();
    channel->publish(7, -5, true, 1000);
    check(channel->service_once(1000), "fresh source command services cleanly");
    check_frames(
        recorder.frames,
        {
            bytes(rectcam::M0CommandChannel::enable_frame(0x01, true)),
            bytes(rectcam::M0CommandChannel::enable_frame(0x02, true)),
            bytes(rectcam::M0CommandChannel::stop_frame(0x01)),
            bytes(rectcam::M0CommandChannel::stop_frame(0x02)),
            bytes(rectcam::M0CommandChannel::velocity_frame(0x01, 7)),
            bytes(rectcam::M0CommandChannel::velocity_frame(0x02, -5)),
        },
        "arming enables both axes before publishing velocity commands");

    recorder.clear();
    check(channel->service_once(1099), "99 ms old command remains active");
    check_frames(
        recorder.frames,
        {
            bytes(rectcam::M0CommandChannel::velocity_frame(0x01, 7)),
            bytes(rectcam::M0CommandChannel::velocity_frame(0x02, -5)),
        },
        "before 100 ms the command refresh still carries velocity");

    recorder.clear();
    check(channel->service_once(1100), "100 ms watchdog service succeeds");
    check_frames(
        recorder.frames,
        {
            bytes(rectcam::M0CommandChannel::stop_frame(0x01)),
            bytes(rectcam::M0CommandChannel::stop_frame(0x02)),
        },
        "at 100 ms source age both axes receive STOP");
    check(channel->summary().find("READY=1 YRPM=0 PRPM=0")
              != std::string::npos,
          "100 ms watchdog keeps the link enabled but zeroes both RPMs");

    recorder.clear();
    check(channel->service_once(1299), "299 ms watchdog service succeeds");
    bool disabled_before_boundary = false;
    for (const auto &frame : recorder.frames) {
        disabled_before_boundary = disabled_before_boundary
            || frame == bytes(
                rectcam::M0CommandChannel::enable_frame(0x01, false))
            || frame == bytes(
                rectcam::M0CommandChannel::enable_frame(0x02, false));
    }
    check(!disabled_before_boundary,
          "at 299 ms the source watchdog has not disabled either axis");

    recorder.clear();
    check(channel->service_once(1300), "300 ms watchdog service succeeds");
    check_frames(
        recorder.frames,
        {
            bytes(rectcam::M0CommandChannel::stop_frame(0x01)),
            bytes(rectcam::M0CommandChannel::stop_frame(0x02)),
            bytes(rectcam::M0CommandChannel::enable_frame(0x01, false)),
            bytes(rectcam::M0CommandChannel::enable_frame(0x02, false)),
        },
        "at 300 ms source age both axes receive STOP and DISABLE");
    check(channel->summary().find("READY=0 YRPM=0 PRPM=0")
              != std::string::npos,
          "300 ms watchdog marks the command link not ready");
    check(channel->close(), "watchdog test channel closes safely");
}

// 场景：底层只写出部分字节。期望：判为严重通信错误并进入安全态，而非发送残帧。
void test_short_write_failure()
{
    FrameRecorder recorder;
    auto channel = make_channel(recorder);
    recorder.clear();
    recorder.short_writes = true;
    channel->arm();
    channel->publish(4, -3, true, 2000);

    check(!channel->service_once(2000),
          "first short-write service cycle reports failure");
    check(!channel->service_once(2010),
          "second short-write service cycle reports failure");
    bool threw = false;
    try {
        (void)channel->service_once(2020);
    } catch (const rectcam::CommunicationError &) {
        threw = true;
    }
    check(threw,
          "third consecutive short-write cycle raises CommunicationError");
    const std::string summary = channel->summary();
    check(summary.find("TXE=18 SHORT=18") != std::string::npos,
          "every partial UART frame is counted as an error and short write");

    recorder.short_writes = false;
    check(channel->close(), "short-write test recovers for safe close");
}

// 场景：驱动返回既非字节数也非已知错误码。期望：归类 UNKNOWN 并触发故障保护。
void test_unknown_write_result()
{
    FrameRecorder recorder;
    auto channel = make_channel(recorder);
    recorder.clear();
    recorder.forced_result = -6;
    channel->arm();
    channel->publish(2, -2, true, 3000);
    check(!channel->service_once(3000),
          "negative SDK-style UART result reports a failed cycle");
    const std::string summary = channel->summary();
    check(summary.find("SHORT=0") != std::string::npos &&
              summary.find("UNKNOWN=0") == std::string::npos,
          "out-of-range UART results are UNKNOWN rather than short writes");
    recorder.forced_result.reset();
    check(channel->close(), "unknown-result test recovers for safe close");
}

} // namespace

int main()
{
    test_protocol_golden_frames();
    test_bankers_rounding_and_slew();
    test_final_control_tuning_and_prediction_hold();
    test_mapping_distance_and_laser();
    test_initial_safe_state();
    test_source_watchdogs();
    test_short_write_failure();
    test_unknown_write_result();
    if (failures != 0) {
        std::cerr << failures << " control host test(s) failed\n";
        return 1;
    }
    std::cout << "control host tests passed\n";
    return 0;
}
