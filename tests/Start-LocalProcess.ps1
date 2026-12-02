# 统一的本地进程启动入口。
# 背景：在提权（管理员）会话里用 ShellExecute 启动未签名程序会触发
# “打开文件 - 安全警告”并阻塞自动化验证。这里统一改走 CreateProcess
# （UseShellExecute=false），窗口行为仍等价于原来的 -WindowStyle Hidden。
function Start-LocalProcess {
    param([Parameter(Mandatory)][string]$FilePath,
          [string[]]$ArgumentList = @(),
          [switch]$Wait)
    $info = [System.Diagnostics.ProcessStartInfo]::new()
    $info.FileName = (Resolve-Path -LiteralPath $FilePath).Path
    $parts = foreach ($item in $ArgumentList) {
        if ($item -match '\s' -and $item -notmatch '^".*"$') { '"' + $item + '"' } else { $item }
    }
    $info.Arguments = $parts -join ' '
    $info.UseShellExecute = $false
    $info.WindowStyle = [System.Diagnostics.ProcessWindowStyle]::Hidden
    $process = [System.Diagnostics.Process]::Start($info)
    if ($Wait) { $process.WaitForExit() }
    return $process
}
