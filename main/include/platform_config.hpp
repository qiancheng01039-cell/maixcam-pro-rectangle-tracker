#pragma once

#include <cstdint>

namespace rectcam::config {

constexpr const char *kBuildVersion = "maixcdk-1.3-native-reacquire50";

constexpr const char *kUartPort = "/dev/ttyS1";
constexpr int kUartBaudrate = 115200;
constexpr const char *kUartRxPin = "A18";
constexpr const char *kUartTxPin = "A19";
constexpr const char *kUartRxFunction = "UART1_RX";
constexpr const char *kUartTxFunction = "UART1_TX";
constexpr std::uint8_t kYawAddress = 0x01;
constexpr std::uint8_t kPitchAddress = 0x02;
constexpr std::uint8_t kFrameChecksum = 0x6B;
constexpr int kEnableRefreshMs = 200;
constexpr int kCommandRefreshMs = 80;
constexpr int kUartServiceIntervalMs = 10;
constexpr int kSourceStopTimeoutMs = 100;
constexpr int kSourceDisableTimeoutMs = 300;
constexpr int kSafeRetries = 3;
constexpr int kMaximumConsecutiveTxFailures = 3;
constexpr int kRawMaximumRpm = 15;
constexpr int kRawAcceleration = 10;

} // namespace rectcam::config
