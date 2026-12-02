using System.Globalization;

namespace Nocturne;
internal enum VignetteAnimationSpeed { Fast = 0, Balanced = 1, Elegant = 2 }
internal enum DesktopBlurRate { VSync = 0, Hz15 = 15, Hz30 = 30, Hz60 = 60, Hz90 = 90, Hz120 = 120, Still = -1 }
internal enum PerformanceTier { Auto = -1, Quiet = 0, Balanced = 1, Quality = 2 }
internal enum VignetteCurve { SmoothStep = 0, Linear = 1, Cosine = 2, Gaussian = 3, Exponential = 4 }
internal enum AppRuleMode { Off = 0, Blacklist = 1, Whitelist = 2 }

internal readonly record struct VignetteAnimationDurations(int Fast, int Balanced, int Elegant)
{
    public const int Maximum = 5000;
    public static VignetteAnimationDurations Defaults => new(520, 800, 1200);
}

internal sealed record Settings(double Opacity = 0.68, double Radius = 0.48, double Feather = 0.65,
    double Shape = 1, double CenterX = 0.5, double CenterY = 0.5, int Tint = 0,
    bool PrimaryOnly = false, bool DarkenIcons = false, bool FocusOnly = false,
    bool BlurEnabled = false, double BlurRadius = 12,
    bool SaturationEnabled = false, double Saturation = 40,
    VignetteAnimationSpeed VignetteSpeed = VignetteAnimationSpeed.Balanced,
    VignetteCurve Curve = VignetteCurve.SmoothStep, string? TintColor = null,
    PerformanceTier Tier = PerformanceTier.Auto,
    AppRuleMode RuleMode = AppRuleMode.Off, string RuleApps = "", string HotkeyPause = "",
    bool FirstRun = true)
{
    public VignetteAnimationDurations AnimationDurations { get; init; } = VignetteAnimationDurations.Defaults;
    public static readonly string[] CurveNames = ["平滑", "线性", "余弦", "高斯", "指数"];

    // 与原生 app_rules.h 的 Normalize 同语义：小写、去 .exe、分号连接、忽略空段。
    // Parse 与 Serialize 共用这一份实现，避免两处漂移。
    internal static string NormalizeApps(string text) {
        List<string> items = [];
        foreach (string raw in text.Split(';', ','))
        {
            string item = raw.Trim();
            if (item.EndsWith(".exe", StringComparison.OrdinalIgnoreCase)) item = item[..^4];
            if (item.Length > 0) items.Add(item.ToLowerInvariant());
        }
        return string.Join(';', items);
    }
    public const DesktopBlurRate DefaultBlurRenderRate = DesktopBlurRate.Hz30;
    public DesktopBlurRate BlurRenderRate { get; init; } = DefaultBlurRenderRate;

    public static string DirectoryPath => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Nocturne");
    public static string FilePath => Path.Combine(DirectoryPath, "settings.ini");
    public static Settings Load() => Parse(File.Exists(FilePath) ? File.ReadAllLines(FilePath) : Array.Empty<string>());

    internal static Settings Parse(IEnumerable<string> lines)
    {
        var d = new Dictionary<string, string>();
        foreach (var line in lines)
        {
            var p = line.Split('=', 2);
            if (p.Length == 2) d[p[0].Trim()] = p[1].Trim();
        }
        double Number(string k, double fallback, double min, double max) =>
            d.TryGetValue(k, out var s) && double.TryParse(s, NumberStyles.Float, CultureInfo.InvariantCulture, out var n) && double.IsFinite(n)
                ? Math.Clamp(n, min, max) : fallback;
        double rate = Number("blurRenderRate", double.NaN, double.MinValue, double.MaxValue);
        double tierRaw = Number("performanceTier", (double)PerformanceTier.Auto, double.MinValue, double.MaxValue);
        int tier = tierRaw == (int)tierRaw && Enum.IsDefined(typeof(PerformanceTier), (int)tierRaw)
            ? (int)tierRaw : (int)PerformanceTier.Auto;
        double ruleRaw = Number("ruleMode", (double)AppRuleMode.Off, double.MinValue, double.MaxValue);
        int ruleMode = ruleRaw == (int)ruleRaw && Enum.IsDefined(typeof(AppRuleMode), (int)ruleRaw)
            ? (int)ruleRaw : (int)AppRuleMode.Off;
        double legacyMode = Number("blurMode", Number("blurFreezeAfterFade", 0, 0, 1) == 1 ? 2 : -1, 0, 2);
        var defaults = VignetteAnimationDurations.Defaults;
        int Duration(string key, int fallback) => (int)Number(key, fallback, 0, VignetteAnimationDurations.Maximum);
        string? Color(string key) {
            if (!d.TryGetValue(key, out var value)) return null;
            string text = value.Trim();
            if (text.StartsWith('#')) text = text[1..];
            if (text.Length != 6) return null;
            foreach (char digit in text)
                if (!((digit >= '0' && digit <= '9') || (digit >= 'a' && digit <= 'f') || (digit >= 'A' && digit <= 'F'))) return null;
            return "#" + text.ToUpperInvariant();
        }
        // 与原生 app_rules.h 的 Normalize 同语义：小写、去 .exe、分号连接、忽略空段。
        // （类级静态方法，供 Parse 与 Serialize 共用，避免两份实现漂移。）
        return new(Number("opacity", .68, 0, 1), Number("radius", .48, .05, 1.5), Number("feather", .65, .05, 1.5),
            Number("shape", 1, .3, 2.5), Number("centerX", .5, 0, 1), Number("centerY", .5, 0, 1),
            (int)Number("tint", 0, 0, 2), Number("primaryOnly", 0, 0, 1) == 1,
            Number("darkenIcons", 0, 0, 1) == 1, Number("focusOnly", 0, 0, 1) == 1,
            Number("blurEnabled", 0, 0, 1) == 1, Number("blurRadius", 12, 0, 48),
            Number("saturationEnabled", 0, 0, 1) == 1, Number("saturation", 40, 0, 100),
            (VignetteAnimationSpeed)(int)Number("vignetteSpeed", (int)VignetteAnimationSpeed.Balanced, 0, 2),
            (VignetteCurve)(int)Number("vignetteCurve", (int)VignetteCurve.SmoothStep, 0, 4), Color("tintColor"),
            (PerformanceTier)tier,
            (AppRuleMode)ruleMode, NormalizeApps(d.TryGetValue("ruleApps", out var ruleApps) ? ruleApps : ""),
            d.TryGetValue("hotkeyPause", out var hotkey) ? hotkey.Trim() : "",
            !(d.TryGetValue("firstRun", out var firstRun) && firstRun.Trim() == "0"))
        {
            BlurRenderRate = rate switch
            {
                -1 or 0 or 15 or 30 or 60 or 90 or 120 => (DesktopBlurRate)(int)rate,
                _ when legacyMode == 0 => DesktopBlurRate.VSync,
                _ when legacyMode == 1 => DesktopBlurRate.Hz15,
                _ when legacyMode == 2 => DesktopBlurRate.Still,
                _ => DefaultBlurRenderRate
            },
            AnimationDurations = new(Duration("vignetteFastMs", defaults.Fast),
                Duration("vignetteBalancedMs", defaults.Balanced), Duration("vignetteElegantMs", defaults.Elegant))
        };
    }
    public void Save()
    {
        Directory.CreateDirectory(DirectoryPath);
        File.WriteAllText(FilePath + ".tmp", Serialize(), new System.Text.UTF8Encoding(false));
        File.Move(FilePath + ".tmp", FilePath, true);
    }

    internal string Serialize()
    {
        string content = FormattableString.Invariant($"[vignette]\nopacity={Opacity:F6}\nradius={Radius:F6}\nfeather={Feather:F6}\nshape={Shape:F6}\ncenterX={CenterX:F6}\ncenterY={CenterY:F6}\ntint={Tint}\nprimaryOnly={(PrimaryOnly ? 1 : 0)}\ndarkenIcons={(DarkenIcons ? 1 : 0)}\nfocusOnly={(FocusOnly ? 1 : 0)}\nblurEnabled={(BlurEnabled ? 1 : 0)}\nblurRadius={BlurRadius:F6}\nsaturationEnabled={(SaturationEnabled ? 1 : 0)}\nsaturation={Saturation:F6}\nvignetteSpeed={(int)VignetteSpeed}\n");
        content += FormattableString.Invariant($"vignetteFastMs={AnimationDurations.Fast}\nvignetteBalancedMs={AnimationDurations.Balanced}\nvignetteElegantMs={AnimationDurations.Elegant}\n");
        content += FormattableString.Invariant($"vignetteCurve={(int)Curve}\ntintColor={TintColor ?? string.Empty}\n");
        content += FormattableString.Invariant($"performanceTier={(int)Tier}\n");
        content += FormattableString.Invariant($"ruleMode={(int)RuleMode}\nruleApps={NormalizeApps(RuleApps)}\nhotkeyPause={HotkeyPause.Trim()}\n");
        content += FormattableString.Invariant($"firstRun={(FirstRun ? 1 : 0)}\n");
        return content + FormattableString.Invariant($"blurRenderRate={(int)BlurRenderRate}\n");
    }
}
