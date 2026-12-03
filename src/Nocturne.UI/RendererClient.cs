using System.Diagnostics;
using System.Runtime.InteropServices;

namespace Nocturne;

// 设置界面与原生后台的进程交接协议（停止事件 → 等待旧实例退出 → 启动新实例 →
// 等待 applied 事件 → 读取 status.txt）。所有事件名与等待时限与原实现逐项一致，
// 安装更新与应用参数共用同一条停止路径。
using System.Diagnostics;

internal static class RendererClient
{
    private const string StopEvent = @"Local\Nocturne.Stop.v1";
    private const string AppliedEvent = @"Local\Nocturne.Applied.v1";
    private const string ControllerClass = "Nocturne.Controller";

    internal static string ExePath => Path.Combine(AppContext.BaseDirectory, "Nocturne.Renderer.exe");
    internal static bool Exists => File.Exists(ExePath);
    internal static string StatusPath => Path.Combine(Settings.DirectoryPath, "status.txt");

    // 返回停止事件是否存在；false 表示后台未运行。
    internal static bool RequestStop()
    {
        try { using var stop = EventWaitHandle.OpenExisting(StopEvent); stop.Set(); return true; }
        catch (WaitHandleCannotBeOpenedException) { return false; }
    }

    // 停止旧后台并等待本会话内的实例全部退出；超时抛出与原实现相同的错误。
    internal static async Task StopAndWaitExitAsync(CancellationToken token)
    {
        using var current = Process.GetCurrentProcess();
        var running = Process.GetProcessesByName("Nocturne.Renderer");
        try
        {
            RequestStop();
            foreach (var old in running)
                if (old.SessionId == current.SessionId && !old.WaitForExit(5000))
                    throw new InvalidOperationException("旧后台尚未退出，请从托盘退出暗角后重试。");
        }
        finally { foreach (var old in running) old.Dispose(); }
        await Task.CompletedTask;
        token.ThrowIfCancellationRequested();
    }

    // 安装更新路径：等待控制器窗口消失；true 表示已全部退出。
    internal static async Task<bool> WaitForControllerGoneAsync(CancellationToken token)
    {
        for (int attempt = 0; attempt < 50 && FindWindow(ControllerClass, null) != IntPtr.Zero; attempt++)
            await Task.Delay(100, token);
        return FindWindow(ControllerClass, null) == IntPtr.Zero;
    }

    internal static Process Launch() =>
        Process.Start(new ProcessStartInfo(ExePath) { UseShellExecute = false })
            ?? throw new InvalidOperationException("无法启动桌面后台。");

    // 后台已在运行时优先走重载信号：不重启进程、不重建桌面表面。
    internal static bool IsControllerRunning() => FindWindow(ControllerClass, null) != IntPtr.Zero;

    internal static async Task<bool> ReloadAsync(TimeSpan timeout)
    {
        try { using var reload = EventWaitHandle.OpenExisting(@"Local\Nocturne.Reload.v1"); reload.Set(); }
        catch (WaitHandleCannotBeOpenedException) { return false; }
        return await WaitForAppliedAsync(timeout);
    }

    // 等待后台确认应用完成（Local\Nocturne.Applied.v1），语义与原实现一致：先建再 Reset。
    internal static async Task<bool> WaitForAppliedAsync(TimeSpan timeout)
    {
        return await Task.Run(() =>
        {
            using var applied = new EventWaitHandle(false, EventResetMode.AutoReset, AppliedEvent);
            applied.Reset();
            return applied.WaitOne(timeout);
        });
    }

    // 状态文件存在则返回内容（可能为空串）；不存在返回 null。
    internal static string? TryReadStatus()
    {
        try { return File.Exists(StatusPath) ? File.ReadAllText(StatusPath).Trim() : null; }
        catch (Exception) { return null; }
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindow(string className, string? windowName);
}
