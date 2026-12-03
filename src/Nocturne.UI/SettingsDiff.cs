namespace Nocturne;

// 应用前改动摘要：当前参数相对默认/出厂的全部偏差，逐项一行说明影响。
// 纪律：不隐藏任何改动——每个有偏差的序列化字段都必须出现，缺失即测试失败。
internal static class SettingsDiff
{
    internal static IReadOnlyList<string> Describe(Settings settings)
    {
        List<string> lines = [];
        var defaults = new Settings();
        void One<T>(T changed, T baseline, string name, string impact, Func<T, string>? format = null)
        {
            if (EqualityComparer<T>.Default.Equals(changed, baseline)) return;
            string Format(T value) => format is null
                ? value?.ToString() ?? string.Empty : format(value);
            lines.Add($"{name}：{Format(baseline)} → {Format(changed)}（{impact}）");
        }
        One(settings.Opacity, defaults.Opacity, "暗角浓度", "数值越大边缘越暗", value => value.ToString("F2"));
        One(settings.Radius, defaults.Radius, "暗角半径", "数值越大覆盖范围越大", value => value.ToString("F2"));
        One(settings.Feather, defaults.Feather, "过渡羽化", "数值越大边缘过渡越平缓", value => value.ToString("F2"));
        One(settings.Shape, defaults.Shape, "椭圆比例", "偏离 1 越大形状越扁", value => value.ToString("F2"));
        One(settings.CenterX, defaults.CenterX, "中心横向", "暗角中心左右偏移", value => value.ToString("F2"));
        One(settings.CenterY, defaults.CenterY, "中心纵向", "暗角中心上下偏移", value => value.ToString("F2"));
        One(settings.Tint, defaults.Tint, "色调预设", "0=无 1=墨蓝 2=暖棕");
        if (settings.PrimaryOnly != defaults.PrimaryOnly)
            lines.Add(settings.PrimaryOnly ? "屏幕范围：所有屏幕 → 仅主屏幕（其余屏幕不生效）" : "屏幕范围：仅主屏幕 → 所有屏幕");
        if (settings.DarkenIcons != defaults.DarkenIcons)
            lines.Add(settings.DarkenIcons ? "桌面图标：保护 → 一并压暗" : "桌面图标：一并压暗 → 保护原色");
        if (settings.FocusOnly != defaults.FocusOnly)
            lines.Add(settings.FocusOnly ? "出现时机：常驻 → 仅存在应用窗口时显示" : "出现时机：仅存在应用窗口时 → 常驻");
        One(settings.BlurEnabled, defaults.BlurEnabled, "桌面模糊", "模糊壁纸以外的窗口背景区域");
        One(settings.BlurRadius, defaults.BlurRadius, "模糊强度", "数值越大越模糊", value => value.ToString("F1"));
        One(settings.SaturationEnabled, defaults.SaturationEnabled, "桌面降饱和", "降低壁纸饱和度");
        One(settings.Saturation, defaults.Saturation, "降饱和幅度", "0=无色 100=原色", value => value.ToString("F0"));
        One(settings.VignetteSpeed, defaults.VignetteSpeed, "动画速度", "切换窗口时的淡入淡出速度");
        One(settings.AnimationDurations.Fast, defaults.AnimationDurations.Fast, "快速动画", "毫秒", value => value.ToString());
        One(settings.AnimationDurations.Balanced, defaults.AnimationDurations.Balanced, "均衡动画", "毫秒", value => value.ToString());
        One(settings.AnimationDurations.Elegant, defaults.AnimationDurations.Elegant, "优雅动画", "毫秒", value => value.ToString());
        One(settings.Curve, defaults.Curve, "衰减曲线", "暗角从边缘到中心的过渡形状");
        if (settings.TintColor != defaults.TintColor)
            lines.Add($"自定义色调：{(defaults.TintColor ?? "未设置")} → {settings.TintColor ?? "未设置"}（覆盖色调预设）");
        One(settings.Tier, defaults.Tier, "性能档", "自动=按设备推荐，档位决定模糊帧率");
        One(settings.RuleMode, defaults.RuleMode, "按应用规则", "黑名单命中时隐藏，白名单仅命中时显示");
        if (settings.RuleApps != defaults.RuleApps)
            lines.Add($"进程名单：{(defaults.RuleApps.Length == 0 ? "空" : defaults.RuleApps)} → {(settings.RuleApps.Length == 0 ? "空" : settings.RuleApps)}");
        if (settings.HotkeyPause != defaults.HotkeyPause)
            lines.Add($"暂停热键：{(defaults.HotkeyPause.Length == 0 ? "未设置" : defaults.HotkeyPause)} → {(settings.HotkeyPause.Length == 0 ? "未设置" : settings.HotkeyPause)}");
        One(settings.BlurRenderRate, defaults.BlurRenderRate, "模糊帧率", "决定壁纸重采样节奏");
        return lines;
    }
}
