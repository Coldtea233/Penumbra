<div align=center>
  <img src="assets/branding/AppIcon.png" width=130 />
<h1>Penumbra<br />沉浸式桌面</h1>

**为桌面添加暗角与虚化，把专注交给前台窗口**
<div>
  <img src="https://github.com/user-attachments/assets/fa8d5b00-ac71-4e28-a2b2-a290efa95ec7" width=600/>
</div>
专注 · 自然 · 聚焦

**[下载最新版 ↗](https://github.com/Coldtea233/Penumbra/releases)  ·  [反馈问题](https://github.com/Coldtea233/Penumbra/issues)**

<i><sub>Penumbra：n.（天文/光学）半影；边缘，模糊地带</sub></i>
<div align=left>

- **优秀的性能**：约30MB内存占用 0.02% CPU占用
- **分场景生效**: 桌面无窗口时禁用 暗角/模糊/饱和度 （可开关）
- **非线性动画**：淡入淡出动画使用可调节速率的缓出曲线
- **原生WinUI3界面**：配置界面使用Windows原生Fluent Design设计语言
- **性能档位**：自动能力探测推荐 安静/均衡/画质 三档，模糊重绘帧率按档取 15/30/60 Hz
- **按应用生效**：黑/白名单进程规则与全局暂停热键，规则不匹配时零额外进程查询
- **暗角可定制**：5 种衰减曲线与任意 #RRGGBB 色调，支持 td 预设导入导出
- **无需 Wallpaper Engine**：降饱和度在无 WE 的 Win11 上锚定系统壁纸层生效
- **应用不闪动**：参数应用走增量重载，桌面表面不重建、动画不重播

## 效果预览

这里是我的参数喵，模糊半径3px，饱和度60%，四个暗角参数依次为60、50、100、100
<p align="center">
  <img width="2880" height="1620" alt="image" src="https://github.com/user-attachments/assets/6636dff0-8c32-4dd5-a07a-c3026a6b61ca" />

</p>

## 性能报告

- **测试平台**：CPU:i5-12500H (2.50 GHz) / GPU:Intel Iris Xe Graphics/ RAM：16GB / 2880×1620、120 Hz
- **性能表现**: 后台静止：整机 CPU 约 0.02%，工作集约 28.5 MiB，私有内存约 1.6 MiB。
- 连续 24 次动画：整机 CPU 平均约 0.24%，平均帧提交耗时 0.46 毫秒
- WinUI 设置窗口另占约 119 MiB 私有内存，关闭界面即可释放。

## 构建

当前版本为 **v1.11.0** 需要 .NET 8 SDK、可访问 NuGet 的网络、Windows x64 和 llvm-mingw UCRT x64 工具链。本次使用 20261020 版 llvm-mingw。

```powershell
./build.ps1 -Toolchain 'D:\Tools\llvm-mingw-20261020-ucrt-x86_64'
# 生成内部 Windows Installer 载荷，再打包为对外发布的 EXE
./installer/build-installer.ps1 -Toolchain 'D:\Tools\llvm-mingw-20261020-ucrt-x86_64'
./installer/build-exe-installer.ps1 -Toolchain 'D:\Tools\llvm-mingw-20261020-ucrt-x86_64' -PayloadPath './dist/release-v1.11.0/Penumbra-v1.11.0-Setup-x64.msi' -OutputDirectory './dist/release-v1.11.0' -IconPath './assets/branding/AppIcon.ico'
# 原生动画、图标保护、快速反向和资源释放测试，不操作现有应用窗口
./tests/run.ps1 -Toolchain 'D:\Tools\llvm-mingw-20261020-ucrt-x86_64'
```

## 发行目录

```text
Penumbra-v1.11.0/
  Penumbra.exe   启动入口（启动界面后立即退出，不常驻）
  README.md      使用说明
  app/           程序本体、后台、全部 DLL、语言和头像资源
  docs/          验证记录和第三方许可
```

语言资源保留运行库要求的相对路径，统一收纳在 `app` 内，不手动改名或打散 DLL。后台的托盘设置入口与登录启动仍指向 `app` 内的程序；移动整个发行文件夹后，应重新应用登录启动选项。

安装版可从 Windows 设置的“已安装的应用”中卸载。卸载前请退出设置和后台；卸载保留 `%LOCALAPPDATA%\Nocturne` 中的个人参数，只清理指向本次安装位置的登录启动项，不删除其他便携目录或它们的启动项。安装版与便携版共用设置，不建议同时运行。

体积优化使用 WinUI 组件包代替全量 Windows App SDK 包，不分发本软件未使用的 ML、AI、Widgets 等组件；启用 .NET 部分裁剪并关闭调试符号。仍为自包含便携版，不要求另装 .NET 或 Windows App Runtime。本次没有将 DLL 压缩为运行时自解压包，避免额外解压缓存


## 文件与隐私

配置与状态：`%LOCALAPPDATA%\Nocturne\settings.ini` 和 `status.txt`。异常时可能写入 `ui-error.txt` / `startup-error.txt`。

程序不修改壁纸文件。启动设置窗口或点击“检查更新”时会访问 GitHub 官方 Release API；API 不可用时使用同仓库的官方最新发布链接进行只读检查。不携带账号令牌，不上传配置、桌面图像或使用数据，不自动下载安装；常驻后台不联网检查。主动点击作者主页或更新发布页链接才会交给浏览器打开。桌面预览在打开设置、点击刷新或应用时读取，包含图标，只保留在设置进程内存。捕获目标为桌面窗口树，已有的独立暗角表面与普通应用窗口不属于该窗口树；刷新期间不隐藏暗角、不模拟快捷键、不改变应用窗口状态。

登录启动使用当前用户的 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\Nocturne`。移动发行目录后需重新应用此选项；取消勾选并应用可移除启动项，关闭暗角本身不取消登录启动。退出后台后透明表面随进程释放。
</div>
