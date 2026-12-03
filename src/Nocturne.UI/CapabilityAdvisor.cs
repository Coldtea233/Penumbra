using System.Runtime.InteropServices;

namespace Nocturne;

// 首启推荐档：与原生 capabilities.h 的 Recommend 逐项镜像（真值表由两侧测试
// 共同锁定）。探测只读显示设置与注册表，一次完成，无轮询。
internal static class CapabilityAdvisor
{
    internal static bool CompositionAvailable =>
        OperatingSystem.IsWindowsVersionAtLeast(10, 0, 22000);

    [StructLayout(LayoutKind.Sequential)]
    private struct Rect { public int Left, Top, Right, Bottom; }

    private delegate bool MonitorCallback(IntPtr monitor, IntPtr dc, ref Rect rect, IntPtr data);

    [DllImport("user32.dll")]
    private static extern bool EnumDisplayMonitors(IntPtr dc, IntPtr clip, MonitorCallback callback, IntPtr data);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern bool GetMonitorInfoW(IntPtr monitor, ref MonitorInfo info);

    [DllImport("user32.dll", SetLastError = true)]
    private static extern bool EnumDisplaySettingsExW(string device, int mode, ref DevMode devMode, uint flags);

    [DllImport("user32.dll")]
    private static extern bool SystemParametersInfoW(uint action, uint size, ref HighContrast highContrast, uint update);

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct MonitorInfo
    {
        public int Size;
        public Rect Monitor;
        public Rect Work;
        public uint Flags;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Device;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct DevMode
    {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Device;
        public ushort SpecVersion, DriverVersion, Size, DriverExtra, Fields, Orientation;
        public ushort PaperSize, PaperLength, PaperWidth, Scale, Copies, DefaultSource, PrintQuality;
        public ushort Color, Duplex, YResolution, TTOption, Collate, FormName;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string FormName2;
        public ushort LogPixels;
        public uint BitsPerPel, PelWidth, PelHeight, DisplayFlags, DisplayFrequency;
        public uint DisplayFrequency2, DisplayFrequency3;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct HighContrast
    {
        public uint Size, Flags;
    }

    internal sealed record Survey(
        bool Composition, bool Transparency, int Monitors, int RefreshHz,
        ulong Pixels, bool MixedDpi);

    // 探测回调要求 ref Rect 签名，C# 12 lambda 不支持 ref 参数 → 静态方法 + 静态暂存。
    // Detect 一次只在一个线程上运行；暂存仅生命周期内有效。
    private static int scanMonitors;
    private static ulong scanPixels;
    private static int scanFirstDpi;
    private static bool scanMixedDpi;
    private static string? scanPrimaryDevice;

    private static bool ScanMonitor(IntPtr monitor, IntPtr dc, ref Rect rect, IntPtr data)
    {
        int width = rect.Right - rect.Left, height = rect.Bottom - rect.Top;
        if (width > 0 && height > 0)
        {
            scanPixels += (ulong)((long)width * height);
            int dpi = QueryMonitorDpi(monitor);
            if (scanMonitors == 0) scanFirstDpi = dpi;
            else if (dpi != scanFirstDpi) scanMixedDpi = true;
        }
        scanMonitors++;
        return true;
    }

    private static bool FindPrimaryMonitor(IntPtr monitor, IntPtr dc, ref Rect rect, IntPtr data)
    {
        var item = new MonitorInfo();
        item.Size = Marshal.SizeOf<MonitorInfo>();
        if (GetMonitorInfoW(monitor, ref item) && (item.Flags & 1) != 0) scanPrimaryDevice = item.Device; // MONITORINFOF_PRIMARY
        return true;
    }

    internal static Survey Detect()
    {
        scanMonitors = 0; scanPixels = 0; scanFirstDpi = 96; scanMixedDpi = false; scanPrimaryDevice = null;
        EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, ScanMonitor, IntPtr.Zero);
        int refresh = 60;
        EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, FindPrimaryMonitor, IntPtr.Zero);
        if (scanPrimaryDevice is not null)
        {
            var current = new DevMode();
            current.Size = (ushort)Marshal.SizeOf<DevMode>();
            if (EnumDisplaySettingsExW(scanPrimaryDevice, unchecked((int)0xFFFFFFFF), ref current, 0) && current.DisplayFrequency > 1)
                refresh = (int)Math.Min((uint)current.DisplayFrequency, 240);
        }
        return new Survey(CompositionAvailable, TransparencyAllowed(),
            scanMonitors > 0 ? scanMonitors : 1, refresh, scanPixels, scanMixedDpi);
    }

    private static int QueryMonitorDpi(IntPtr monitor)
    {
        try
        {
            if (GetDpiForMonitor(monitor, 0, out uint x, out _) == 0) return (int)x; // MDT_EFFECTIVE_DPI
        }
        catch (DllNotFoundException) { }
        return 96;
    }

    [DllImport("Shcore.dll")]
    private static extern int GetDpiForMonitor(IntPtr monitor, int type, out uint dpiX, out uint dpiY);

    internal static bool TransparencyAllowed()
    {
        var highContrast = new HighContrast();
        highContrast.Size = (uint)Marshal.SizeOf<HighContrast>();
        if (SystemParametersInfoW(0x0043, (uint)Marshal.SizeOf<HighContrast>(), ref highContrast, 0)
            && (highContrast.Flags & 1) != 0) return false; // HCF_HIGHCONTRASTON
        try
        {
            if (!OperatingSystem.IsWindows()) return true; // 平台守卫：分析器据此确认 Registry 仅在 Windows 调用。
            using var key = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(
                @"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize");
            return key?.GetValue("EnableTransparency") is not int value || value != 0;
        }
        catch (Exception) { return true; }
    }

    internal static PerformanceTier Recommend(Survey survey)
    {
        if (!survey.Composition || !survey.Transparency) return PerformanceTier.Quiet;
        if (survey.Monitors >= 3 || survey.Pixels > 12000000 || survey.RefreshHz <= 30) return PerformanceTier.Quiet;
        if (survey.Monitors == 1 && survey.Pixels <= 5000000 && survey.RefreshHz >= 60 && !survey.MixedDpi)
            return PerformanceTier.Quality;
        return PerformanceTier.Balanced;
    }

    // 推荐理由逐条列出，向导必须解释“为什么是这个档”，不允许只给结论。
    internal static IReadOnlyList<string> Reasons(Survey survey)
    {
        List<string> reasons = [];
        if (!survey.Composition) reasons.Add("系统不是 Windows 11 · 使用安静档保守运行");
        else if (!survey.Transparency) reasons.Add("系统透明效果已关闭或处于高对比度 · 使用安静档");
        else
        {
            if (survey.Monitors >= 3) reasons.Add($"检测到 {survey.Monitors} 台屏幕 · 多屏成本高，建议安静档");
            if (survey.Pixels > 12000000) reasons.Add($"屏幕像素规模约 {survey.Pixels / 1000000.0:F1}MP · 超过画质档阈值，建议安静档");
            if (survey.RefreshHz <= 30) reasons.Add($"主屏刷新率 {survey.RefreshHz}Hz · 低刷新率下建议安静档");
            if (survey.Monitors == 1 && survey.Pixels <= 5000000 && survey.RefreshHz >= 60 && !survey.MixedDpi)
                reasons.Add($"单屏 · 约 {survey.Pixels / 1000000.0:F1}MP · {survey.RefreshHz}Hz · 满足画质档条件");
            else if (reasons.Count == 0)
                reasons.Add("屏幕规模介于两档之间 · 默认均衡档");
            if (survey.MixedDpi) reasons.Add("多屏 DPI 不一致 · 使用均衡档");
        }
        return reasons;
    }
}
