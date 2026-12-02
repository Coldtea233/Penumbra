namespace Nocturne;

// 更新检查结果的纯展示映射：UpdateResult → 通知条文案、严重级别与按钮可见性。
// 无 UI 依赖，可单测；PresentUpdateResult 只负责把模型贴到控件上。
using Microsoft.UI.Xaml.Controls;

internal sealed record UpdateNoticeModel(
    string Title,
    string Message,
    InfoBarSeverity Severity,
    bool CanInstall,
    bool ShowActions,
    bool ShowRelease,
    string LinkTooltip,
    string LinkHelp,
    bool ShowBar)
{
    internal static UpdateNoticeModel From(UpdateResult result, bool automatic)
    {
        bool canInstall = result.State == UpdateState.Available && (result.Asset is not null || result.StoreInstallAvailable);
        string message = canInstall ? "发现新版本" : result.Message;
        return new UpdateNoticeModel(
            Title: result.State switch
            {
                UpdateState.Available => result.Version is null ? "发现新版本" : "发现新版本 " + result.Version,
                UpdateState.Current => result.Message,
                _ => "检查更新失败"
            },
            Message: canInstall || result.State == UpdateState.Current ? string.Empty : result.Message,
            Severity: result.State switch
            {
                UpdateState.Current => InfoBarSeverity.Success,
                UpdateState.Failed => InfoBarSeverity.Warning,
                _ => InfoBarSeverity.Informational
            },
            CanInstall: canInstall,
            ShowActions: canInstall || result.ReleasePage is not null,
            ShowRelease: result.ReleasePage is not null,
            LinkTooltip: message,
            LinkHelp: message,
            ShowBar: !(automatic && result.State != UpdateState.Available));
    }
}
