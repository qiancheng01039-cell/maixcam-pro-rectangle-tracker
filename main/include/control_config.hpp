#pragma once

#include <array>

namespace rectcam::config {

// ---------------- 控制坐标、距离模型与激光标定 ----------------
// 相机 320x192 的观测会映射到 320x240 控制平面。距离模型按矩形面积平方根反比估计，
// 当前最大值仍限制为 1500 mm；未现场重标定前不能据此宣称 2 m 落点已准确补偿。
constexpr int kControlWidth = 320;
constexpr int kControlHeight = 240;
constexpr double kReferenceAreaPixels = 3000.0;
constexpr double kReferenceDistanceMm = 1000.0;
constexpr double kMinimumDistanceMm = 500.0;
constexpr double kMaximumDistanceMm = 1500.0;
constexpr int kLaserX = 160;
constexpr int kLaserYAtMinimumDistance = 110;
constexpr int kLaserYAtMaximumDistance = 130;

// ---------------- 电机物理限制与安全斜率 ----------------
// RPM 是下发给 M0 电机控制器的有符号转速。斜率限制避免命令突跳；反向时先以
// 2 RPM 进入，任何非零运动至少 2 RPM，克服电机静摩擦死区。
constexpr int kPanMaximumRpm = 15;
constexpr int kTiltMaximumRpm = 12;
constexpr int kPanDirectionSign = 1;
constexpr int kTiltDirectionSign = 1;
constexpr double kMotorSlewRpmPerSecond = 240.0;
constexpr int kMotorReversalEntryRpm = 2;
constexpr int kMinimumActiveRpm = 2;

// ---------------- 滤波、预测和暂态保持 ----------------
// Kalman 估计位置/速度，时间常数 EMA 抑制测量抖动，90 ms 预测补偿处理与通信延迟。
// 只在视觉 HOLD 的 160 ms 窗口继续预测；500 ms 后清空控制历史并重新捕获。
constexpr double kPanPdKp = 0.04;
constexpr double kPanPdKd = 0.015;
constexpr double kTiltPdKp = 0.04;
constexpr double kTiltPdKd = 0.015;
constexpr double kKalmanProcessNoise = 0.1;
constexpr double kKalmanMeasurementNoise = 2.0;
constexpr double kEmaAlpha = 0.7;
constexpr double kEmaTimeConstantMs = 12.0;
constexpr int kPredictionHorizonMs = 90;
constexpr int kPredictionHoldMs = 160;
constexpr int kControlResetLostMs = 500;
constexpr double kReacquireCenterJumpRatio = 0.25;
constexpr double kReacquireAreaRatioMinimum = 0.4;
constexpr double kReacquireAreaRatioMaximum = 2.5;

// ---------------- 前馈、过冲与振荡抑制 ----------------
// 前馈按目标像素速度提前驱动。误差符号在短窗内频繁翻转时，降低 Kp、提高 Kd，
// 防止快速参数导致中心附近来回摆动。
constexpr double kVelocityFeedForwardPan = 0.08;
constexpr double kVelocityFeedForwardTilt = 0.08;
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

// 大误差使用更高比例增益，小误差提高微分抑制；表必须按 threshold 从大到小排列。
constexpr std::array<GainEntry, 4> kGainTable{{
    {120.0, 0.100, 0.0075},
    {60.0, 0.085, 0.0125},
    {20.0, 0.065, 0.0175},
    {0.0, 0.040, 0.0225},
}};

// 远距离目标像素误差对应更大角度误差，因此按距离放大控制增益。
constexpr std::array<ScaleEntry, 4> kDistanceGainTable{{
    {1200.0, 1.3},
    {900.0, 1.1},
    {600.0, 1.0},
    {0.0, 0.8},
}};

// 快速目标提高比例、减小微分滞后；慢目标反之，减少静止时抖动。
constexpr std::array<VelocityGainEntry, 4> kVelocityGainTable{{
    {15.0, 1.4, 0.7},
    {8.0, 1.2, 0.85},
    {3.0, 1.0, 1.0},
    {0.0, 0.85, 1.2},
}};

// 动态死区随目标速度缩小：运动时避免因固定大死区造成跟随迟钝。
constexpr std::array<IntegerEntry, 3> kDeadzoneTable{{
    {10.0, 6},
    {3.0, 3},
    {0.0, 1},
}};

// 误差越大允许的转速越高；小误差仍保留 3 RPM 上限以快速进入中心。
constexpr std::array<IntegerEntry, 5> kVelocityLimitTable{{
    {120.0, 15},
    {60.0, 12},
    {30.0, 9},
    {10.0, 6},
    {0.0, 3},
}};

// 预测误差接近归一化中心时逐级减速，降低过冲概率。
constexpr std::array<ScaleEntry, 5> kDecelerationTable{{
    {0.5, 1.0},
    {0.3, 0.9},
    {0.15, 0.7},
    {0.05, 0.5},
    {0.0, 0.35},
}};

} // namespace rectcam::config
