#pragma once
#include <cmath>

// 暗角衰减曲线。默认曲线保持原公式的逐字节结果；其余曲线同样满足 f(0)=0、
// f(1)=1 且在区间内单调，避免产生新的视觉断层。
namespace vignette_curve {
enum Curve : int { SmoothStep = 0, Linear = 1, Cosine = 2, Gaussian = 3, Exponential = 4 };
inline constexpr int Count = 5;
inline constexpr double kK = 3;

inline double Factor(int curve, double t) {
    switch (curve) {
    case Linear: return t;
    case Cosine: return (1 - std::cos(3.14159265358979323846 * t)) / 2;
    case Gaussian: return (1 - std::exp(-kK * t * t)) / (1 - std::exp(-kK));
    case Exponential: return (std::exp(kK * t) - 1) / (std::exp(kK) - 1);
    default: return t * t * (3 - 2 * t);
    }
}
}
