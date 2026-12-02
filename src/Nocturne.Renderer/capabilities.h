#pragma once
#include <cstddef>
#include <cstdint>

// 能力探测与性能档。探测在后台启动时做一次（无窗口创建、无轮询）；
// 结果写入 %LOCALAPPDATA%\Nocturne\capabilities.ini 供设置界面读取。
// 用户在 settings.ini 写 performanceTier 可覆盖推荐档；覆盖是显式行为，
// 不得被任何自动探测悄悄改回去。
namespace capabilities {
enum class Tier : int { Quiet = 0, Balanced = 1, Quality = 2 };
constexpr int TierCount = 3;

struct Info {
    bool composition = false;        // Windows 11（build 22000+）
    bool transparency = true;        // 系统透明效果未被关闭、未处于高对比度
    int monitors = 1;
    int refreshHz = 60;
    std::uint64_t pixels = 0;        // 全部屏幕像素总数
    bool mixedDpi = false;
};

// 默认即多数场景最优：Composition 不可用或窗口/像素规模过大时安静，
// 单屏 + 常见像素规模 + 60Hz 以上给画质，其余均衡。
inline constexpr Tier Recommend(const Info& info) {
    if (!info.composition || !info.transparency) return Tier::Quiet;
    if (info.monitors >= 3 || info.pixels > 12000000ull || info.refreshHz <= 30) return Tier::Quiet;
    if (info.monitors == 1 && info.pixels <= 5000000ull && info.refreshHz >= 60 && !info.mixedDpi)
        return Tier::Quality;
    return Tier::Balanced;
}

// 档位到渲染帧率：模糊是唯一随档位连续变化的成本项。
inline constexpr int TierRate(Tier tier) {
    switch (tier) {
    case Tier::Quiet: return 15;
    case Tier::Quality: return 60;
    default: return 30;
    }
}

// 供 ini 解析的档位值：-1 表示自动。
inline constexpr bool IsExplicitTier(int value) { return value >= 0 && value < TierCount; }
}
