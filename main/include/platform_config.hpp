#pragma once

#include <cstdint>

namespace rectcam::config {

// 构建标识会写入启动日志，用于确认设备上运行的不是旧版本。
constexpr const char *kBuildVersion = "maixcdk-1.4-final-lock50";

// ---------------- MaixCAM Pro 到小车主控的 UART1 物理接口 ----------------
// A19 为 TX、A18 为 RX，电平必须是 3.3 V TTL，并与主控共地。
// A16/A17 属于系统通信 UART0，不能拿来连接小车，否则会与 Maix Comm 冲突。
constexpr const char *kUartPort = "/dev/ttyS1";
constexpr int kUartBaudrate = 115200;
constexpr const char *kUartRxPin = "A18";
constexpr const char *kUartTxPin = "A19";
constexpr const char *kUartRxFunction = "UART1_RX";
constexpr const char *kUartTxFunction = "UART1_TX";
constexpr std::uint8_t kYawAddress = 0x01;
constexpr std::uint8_t kPitchAddress = 0x02;
constexpr std::uint8_t kFrameChecksum = 0x6B;

// ---------------- 刷新、看门狗与故障熔断 ----------------
// 控制命令每 80 ms 刷新；100 ms 无新视觉源时先 STOP，300 ms 后 DISABLE。
// 连续三次发送异常即进入故障态，退出时重复三次安全帧提高到达概率。
constexpr int kEnableRefreshMs = 200;
constexpr int kCommandRefreshMs = 80;
constexpr int kUartServiceIntervalMs = 10;
constexpr int kSourceStopTimeoutMs = 100;
constexpr int kSourceDisableTimeoutMs = 300;
constexpr int kSafeRetries = 3;
constexpr int kMaximumConsecutiveTxFailures = 3;

// 原始协议字段边界。它们保护帧编码，不代表云台控制器一定会请求该上限。
constexpr int kRawMaximumRpm = 15;
constexpr int kRawAcceleration = 10;

} // namespace rectcam::config
