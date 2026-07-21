#pragma once

#include <array>

namespace rectcam::config {

constexpr int kControlWidth = 320;
constexpr int kControlHeight = 240;
constexpr double kReferenceAreaPixels = 3000.0;
constexpr double kReferenceDistanceMm = 1000.0;
constexpr double kMinimumDistanceMm = 500.0;
constexpr double kMaximumDistanceMm = 1500.0;
constexpr int kLaserX = 160;
constexpr int kLaserYAtMinimumDistance = 110;
constexpr int kLaserYAtMaximumDistance = 130;

constexpr int kPanMaximumRpm = 15;
constexpr int kTiltMaximumRpm = 12;
constexpr int kPanDirectionSign = 1;
constexpr int kTiltDirectionSign = 1;
constexpr double kMotorSlewRpmPerSecond = 240.0;
constexpr int kMotorReversalEntryRpm = 2;
constexpr int kMinimumActiveRpm = 2;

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

constexpr std::array<GainEntry, 4> kGainTable{{
    {120.0, 0.100, 0.0075},
    {60.0, 0.085, 0.0125},
    {20.0, 0.065, 0.0175},
    {0.0, 0.040, 0.0225},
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
    {10.0, 6},
    {3.0, 3},
    {0.0, 1},
}};

constexpr std::array<IntegerEntry, 5> kVelocityLimitTable{{
    {120.0, 15},
    {60.0, 12},
    {30.0, 9},
    {10.0, 6},
    {0.0, 3},
}};

constexpr std::array<ScaleEntry, 5> kDecelerationTable{{
    {0.5, 1.0},
    {0.3, 0.9},
    {0.15, 0.7},
    {0.05, 0.5},
    {0.0, 0.35},
}};

} // namespace rectcam::config
