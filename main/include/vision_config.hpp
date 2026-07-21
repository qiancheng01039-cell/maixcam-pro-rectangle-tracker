#pragma once

#include <array>

namespace rectcam::config {

// ---------------- 图像尺寸与坐标系 ----------------
// Reference 是最初 800x480 算法的参数标定尺度；Image 是相机实际输出；
// Detection/Global 是低清搜索尺度。所有尺寸保持相同比例，避免非等比缩放使矩形变形。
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

// ---------------- 相机时序与曝光 ----------------
// 60 是驱动请求值，不等于端到端算法 FPS。双缓冲提高持续读取吞吐；12 ms 曝光
// 小于 16.7 ms 帧周期，可降低运动拖影。增益上下限防止等亮度补偿过暗或噪声失控。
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

// ---------------- 仅显示使用的灰度映射 ----------------
// LUT 不参与检测，避免“为了画面好看”改变算法输入。增益 1.05 略微拉开黑白，
// white_level=245 抑制发白；修改这些值只影响屏幕，不应改变识别结果。
constexpr double kContrastGain = 1.05;
constexpr double kContrastPivot = 128.0;
constexpr int kDisplayWhiteLevel = 245;

// ---------------- 严格矩形检测与弱边缘恢复 ----------------
// 严格路径使用较高 Canny 阈值、四边形和直角约束抑制误检；fallback 只在预测 ROI
// 内以低阈值和 3x3 闭运算补齐远距断边。降低阈值会提高召回，也会增加噪声候选。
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

// ---------------- 关联、预测 ROI 与重捕时序 ----------------
// ROI 以最近目标为中心扩展 2 倍，并按速度外推最多 100 ms。IoU、中心距离和面积比
// 共同防止跳到干扰物。首次目标连续两帧确认；160 ms 内漏检只 HOLD，不生成伪测量。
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

// ---------------- 叠加显示与性能统计 ----------------
// 屏幕每四个视觉帧更新一次且由独立线程处理，视觉与 UART 仍逐帧运行。
// 颜色数组统一使用 BGR；显示抗锯齿关闭可减少 CPU 消耗。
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
