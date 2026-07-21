#pragma once

#include <array>

namespace rectcam::config {

constexpr int kReferenceWidth = 800;
constexpr int kReferenceHeight = 480;
constexpr int kImageWidth = 320;
constexpr int kImageHeight = 192;
constexpr int kDetectionWidth = 160;
constexpr int kDetectionHeight = 96;
constexpr int kGlobalDetectionWidth = 160;
constexpr int kGlobalDetectionHeight = 96;
static_assert(kImageWidth * kDetectionHeight ==
                  kImageHeight * kDetectionWidth,
              "capture and detector aspect ratios must match");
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
constexpr int kFallbackCannyThreshold1 = 25;
constexpr int kFallbackCannyThreshold2 = 100;
constexpr int kFallbackMorphologyKernel = 3;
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
constexpr double kNativeRecoveryMinimumFillRatio = 0.80;
constexpr double kSmallFallbackMaximumBoundingArea = 512.0;
// Native fallback limits use 160x96-equivalent area and are scaled internally.
constexpr double kNativeRecoveryMaximumBoundingAreaAtDetectionScale = 96.0;
constexpr double kSmallFallbackMaximumCornerDistance = 1.5;

constexpr double kRoiSearchScale = 2.0;
constexpr int kRoiMinimumMargin = 16;
constexpr double kRoiVelocityAlpha = 0.40;
constexpr int kRoiPredictionMaximumAgeMs = 100;
constexpr double kRoiMaximumPredictionX = 40.0;
constexpr double kRoiMaximumPredictionY = 24.0;
constexpr double kAssociationMinimumIou = 0.05;
constexpr double kAssociationMaximumCenterRatio = 0.8;
constexpr double kGlobalRecoveryMaximumCenterRatio = 1.5;
constexpr double kNativeRecoveryMaximumCenterRatio = 2.0;
constexpr double kAssociationMinimumAreaRatio = 0.25;
constexpr double kAssociationMaximumAreaRatio = 4.0;
constexpr int kAcquisitionConfirmFrames = 2;
constexpr int kAcquisitionConfirmMaximumGapMs = 100;
constexpr int kVisionHoldMs = 160;
constexpr int kNativeRecoveryAfterMissMs = 120;
constexpr int kVisionReacquireAnchorMs = 500;
constexpr int kHighResolutionRoiMaximumPixels =
    kDetectionWidth * kDetectionHeight;
constexpr int kHighResolutionRecoveryEveryFrames = 8;
constexpr int kHighResolutionRecoveryConfirmMaximumGapMs = 450;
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

} // namespace rectcam::config
