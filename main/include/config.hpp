#pragma once

#include <array>
#include <cstdint>

namespace rectcam::config {

constexpr const char *kBuildVersion = "maixcdk-1.2-longrange50";

constexpr int kReferenceWidth = 800;
constexpr int kReferenceHeight = 480;
constexpr int kImageWidth = 320;
constexpr int kImageHeight = 192;
constexpr int kDetectionWidth = 160;
constexpr int kDetectionHeight = 96;
constexpr int kGlobalDetectionWidth = 160;
constexpr int kGlobalDetectionHeight = 96;
static_assert(kDetectionWidth * kGlobalDetectionHeight ==
                  kDetectionHeight * kGlobalDetectionWidth,
              "global and ROI detector aspect ratios must match");

constexpr double kCameraFps = 60.0;
constexpr int kCameraBufferCount = 2;
constexpr int kCameraWarmupFrames = 30;
constexpr int kCameraSettleFrames = 5;
constexpr int kCameraReadTimeoutMs = 250;
constexpr int kCameraExposureUs = 12000;
constexpr int kCameraGainMin = 1024;
constexpr int kCameraGainMax = 32768;
constexpr double kExposureTolerance = 0.10;
constexpr double kGainTolerance = 0.15;

constexpr double kContrastGain = 1.05;
constexpr double kContrastPivot = 128.0;
constexpr int kDisplayWhiteLevel = 245;

constexpr int kCannyThreshold1 = 35;
constexpr int kCannyThreshold2 = 150;
constexpr float kApproxEpsilon = 0.04F;
constexpr float kContourAreaMinRatio = 0.001F;
constexpr float kMaximumAngleCosine = 0.3F;
constexpr int kGaussianBlurSize = 3;
constexpr int kGlobalGaussianBlurSize = 3;
constexpr double kMinimumArea = 40.0;
constexpr double kMinimumSide = 4.0;
constexpr double kGlobalDetectorScale =
    static_cast<double>(kGlobalDetectionWidth) / kDetectionWidth;
constexpr double kGlobalMinimumArea =
    kMinimumArea * kGlobalDetectorScale * kGlobalDetectorScale;
constexpr double kGlobalMinimumSide =
    kMinimumSide * kGlobalDetectorScale;
constexpr double kMinimumAreaRatio = 0.0015;
constexpr double kAspectMinimum = 1.05;
constexpr double kAspectMaximum = 2.5;
constexpr double kCenterMergeDistance = 6.0;
constexpr double kSmallFallbackMinimumRotatedArea = 14.0;
constexpr double kSmallFallbackMinimumSide = 2.5;
constexpr double kSmallFallbackMinimumLongSide = 4.0;
constexpr double kSmallFallbackMaximumAspect = 3.0;
constexpr double kSmallFallbackMinimumFillRatio = 0.60;
constexpr double kSmallFallbackMaximumBoundingArea = 192.0;
constexpr double kSmallFallbackMaximumCornerDistance = 1.5;

constexpr double kRoiSearchScale = 2.0;
constexpr int kRoiMinimumMargin = 12;
constexpr double kRoiVelocityAlpha = 0.40;
constexpr double kRoiMaximumPredictionX = 40.0;
constexpr double kRoiMaximumPredictionY = 24.0;
constexpr double kAssociationMinimumIou = 0.05;
constexpr double kAssociationMaximumCenterRatio = 0.8;
constexpr double kGlobalRecoveryMaximumCenterRatio = 1.5;
constexpr double kAssociationMinimumAreaRatio = 0.25;
constexpr double kAssociationMaximumAreaRatio = 4.0;
constexpr int kAcquisitionConfirmFrames = 2;
constexpr int kAcquisitionConfirmMaximumGapMs = 100;
constexpr int kVisionHoldMs = 120;
constexpr bool kGlobalRecoveryOnFirstMiss = true;

constexpr double kCircleRadiusRatio = 0.11;
constexpr int kCircleSegments = 20;
constexpr int kLineThickness = 2;
constexpr int kDisplayEveryFrames = 4;
constexpr bool kDisplayAntialias = false;
constexpr int kDisplayWorkerNice = 5;
constexpr int kFpsWindowFrames = 30;
constexpr int kPerformanceWindowFrames = 120;

constexpr std::array<int, 3> kOverlayColorBgr{{220, 220, 220}};
constexpr std::array<int, 3> kDiagonalColorBgr{{0, 128, 255}};
constexpr std::array<int, 3> kFpsColorBgr{{255, 220, 0}};
constexpr std::array<int, 3> kLostColorBgr{{0, 0, 255}};
constexpr std::array<int, 3> kTextOutlineColorBgr{{20, 20, 20}};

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

constexpr int kControlWidth = 320;
constexpr int kControlHeight = 240;
constexpr double kReferenceAreaPixels = 3000.0;
constexpr double kReferenceDistanceMm = 1000.0;
constexpr double kMinimumDistanceMm = 500.0;
constexpr double kMaximumDistanceMm = 1500.0;
constexpr int kLaserX = 160;
constexpr int kLaserYAtMinimumDistance = 110;
constexpr int kLaserYAtMaximumDistance = 130;

constexpr int kPanMaximumRpm = 7;
constexpr int kTiltMaximumRpm = 5;
constexpr int kPanDirectionSign = 1;
constexpr int kTiltDirectionSign = 1;
constexpr double kMotorSlewRpmPerSecond = 60.0;
constexpr int kMotorReversalEntryRpm = 2;

constexpr double kPanPdKp = 0.04;
constexpr double kPanPdKd = 0.015;
constexpr double kTiltPdKp = 0.04;
constexpr double kTiltPdKd = 0.015;
constexpr double kKalmanProcessNoise = 0.1;
constexpr double kKalmanMeasurementNoise = 2.0;
constexpr double kEmaAlpha = 0.7;
constexpr double kEmaTimeConstantMs = 28.0;
constexpr int kPredictionHorizonMs = 67;
constexpr int kPredictionHoldMs = 120;
constexpr int kControlResetLostMs = 500;
constexpr double kReacquireCenterJumpRatio = 0.25;
constexpr double kReacquireAreaRatioMinimum = 0.4;
constexpr double kReacquireAreaRatioMaximum = 2.5;

constexpr double kVelocityFeedForwardPan = 0.04;
constexpr double kVelocityFeedForwardTilt = 0.04;
constexpr int kOvershootWindow = 10;
constexpr int kOvershootReversals = 3;
constexpr int kOscillationReversals = 6;
constexpr double kOvershootKpScale = 0.6;
constexpr double kOvershootKdScale = 1.5;
constexpr double kOscillationKpScale = 0.5;
constexpr double kOscillationKdScale = 1.8;

struct GainEntry {
    double threshold;
    double kp;
    double kd;
};

struct ScaleEntry {
    double threshold;
    double scale;
};

struct VelocityGainEntry {
    double threshold;
    double kp_scale;
    double kd_scale;
};

struct IntegerEntry {
    double threshold;
    int value;
};

constexpr std::array<GainEntry, 4> kGainTable{{
    {120.0, 0.075, 0.0075},
    {60.0, 0.055, 0.0125},
    {20.0, 0.040, 0.0175},
    {0.0, 0.020, 0.0225},
}};

constexpr std::array<ScaleEntry, 4> kDistanceGainTable{{
    {1200.0, 1.3},
    {900.0, 1.1},
    {600.0, 1.0},
    {0.0, 0.8},
}};

constexpr std::array<VelocityGainEntry, 4> kVelocityGainTable{{
    {15.0, 1.4, 0.7},
    {8.0, 1.2, 0.85},
    {3.0, 1.0, 1.0},
    {0.0, 0.85, 1.2},
}};

constexpr std::array<IntegerEntry, 3> kDeadzoneTable{{
    {10.0, 8},
    {3.0, 4},
    {0.0, 2},
}};

constexpr std::array<IntegerEntry, 5> kVelocityLimitTable{{
    {120.0, 7},
    {60.0, 6},
    {30.0, 5},
    {10.0, 3},
    {0.0, 2},
}};

constexpr std::array<ScaleEntry, 5> kDecelerationTable{{
    {0.5, 1.0},
    {0.3, 0.8},
    {0.15, 0.5},
    {0.05, 0.3},
    {0.0, 0.2},
}};

} // namespace rectcam::config
