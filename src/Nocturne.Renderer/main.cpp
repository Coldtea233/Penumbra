#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <psapi.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include <cstdint>
#include <memory>
#include <atomic>
#include <process.h>
#include "focus_animation.h"
#include "capabilities.h"
#include "desktop_blur.h"
#include "blur_snapshot.h"
#include "blur_bounds.h"
#include "branding.h"
#include "wallpaper_layer.h"
#include "render_budget.h"
#include "vignette_pixels.h"
#include "app_rules.h"
#include "hotkey_parse.h"
#include "icon_mask.h"
#include "icon_glyph.h"

// Event-driven at rest. A short-lived timer exists only during a transition.
constexpr UINT TrayMessage = WM_APP + 1, ReorderMessage = WM_APP + 2, IconMessage = WM_APP + 3, WindowStateMessage = WM_APP + 4, TrayId = 1;
constexpr UINT SettingsId = 101, ReloadId = 102, PauseId = 103, ExitId = 104;
constexpr UINT BlurBoundsMessage=WM_APP+5, BlurRadiusMessage=WM_APP+6;
constexpr UINT ColorValueMessage=WM_APP+7, ColorHostMessage=WM_APP+8;
struct Params {
    double opacity=.68, radius=.48, feather=.65, shape=1, cx=.5, cy=.5, blurRadius=12, saturation=40;
    int tint=0, curve=vignette_curve::SmoothStep;
    bool customTint=false;
    unsigned char customR=0,customG=0,customB=0;
    bool primary=false, darkenIcons=false, focusOnly=false, blurEnabled=false, saturationEnabled=false;
    int tier=-1;                      // -1 自动，0..2 显式档位
    bool tierExplicit=false;
    int ruleMode=0;                   // app_rules::Mode
    std::vector<std::wstring> rules;
    std::wstring hotkeyPause;         // 原文，注册时解析；空串=未配置
    capabilities::Info capabilitiesInfo;
    blur_snapshot::RenderRate blurRenderRate=blur_snapshot::DefaultRenderRate;
    int animationDurationMs=static_cast<int>(focus_animation::Transition::FullDurationMs(focus_animation::Speed::Balanced));
};
struct Bitmap {
    HDC dc{}; HBITMAP handle{}; HGDIOBJ previous{}; uint32_t* pixels{};
    int width=0, height=0;
    Bitmap()=default;
    Bitmap(const Bitmap&)=delete;
    Bitmap& operator=(const Bitmap&)=delete;
    ~Bitmap() { if(previous) SelectObject(dc,previous); if(handle) DeleteObject(handle); if(dc) DeleteDC(dc); }
    bool Create(int w,int h) {
        if(w<1||h<1||w>32768||h>32768||(int64_t)w*h>160000000) return false;
        width=w; height=h;
        BITMAPINFO bi{}; bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth=w; bi.bmiHeader.biHeight=-h;
        bi.bmiHeader.biPlanes=1; bi.bmiHeader.biBitCount=32; bi.bmiHeader.biCompression=BI_RGB;
        dc=CreateCompatibleDC(nullptr);
        void* bits{}; handle=CreateDIBSection(nullptr,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
        pixels=static_cast<uint32_t*>(bits);
        if(!dc||!handle||!pixels) return false;
        previous=SelectObject(dc,handle);
        if(previous==HGDI_ERROR) previous=nullptr;
        return previous!=nullptr;
    }
};
// Windows retains the submitted layered bitmap. Reuse it for every focus fade;
// no full-screen DIB, GDI scaling or per-pixel icon work on the animation path.
struct Surface { HWND hwnd{}; RECT rect{}; bool uploaded=false; BYTE opacity=0; };
HINSTANCE instance;
HWND controller{}, desktop{}, icons{};
HWND iconList{};
HANDLE stopEvent{}, reloadEvent{}, appliedEvent{};
HANDLE animationTick{};
UINT taskbarCreated;
branding::TrayIcon trayIcon;
UINT previewMessage;
HWINEVENTHOOK foregroundHook{}, minimizeHook{}, reorderHook{}, iconHook{}, windowHook{}, cloakHook{};
HWINEVENTHOOK locationHook{},moveSizeHook{};
HWND occlusionMovingWindow{};
bool occlusionSettling=false;
std::vector<Surface> surfaces;
Params params;
bool paused=false, capturingPreview=false;
bool blurPolicyAllowed=true;
bool iconsDirty=false, animationTimerArmed=false;
// 取不到图标布局时遮罩为空，暗角照常绘制；状态栏据此说明图标会一并变暗。
bool iconMaskUnavailable=false;
bool windowStatePending=false, reorderPending=false, iconPending=false;
double frameIntervalMs=1000.0/60, detectedRefreshHz=0, nextFrameAt=0;
focus_animation::Transition transition;
struct BlurSurface {
    desktop_blur::Engine::Surface composition;
    desktop_blur::ComPtr<desktop_blur::C::ICompositionDrawingSurface> snapshotTexture;
    RECT rect{}, protectedArea{};
    bool protectionValid=false,occluded=false,freezeAttempted=false,stillUnavailable=false;
};
std::unique_ptr<desktop_blur::Engine> blurEngine;
std::vector<BlurSurface> blurSurfaces;
focus_animation::Transition blurTransition;
HANDLE blurAnimationTick{};
bool blurTimerArmed=false;
bool blurBoundsPending=false;
bool blurPreviewSettling=false,streamFallback=false;
HANDLE blurPreviewProcess{};
DWORD blurPreviewClient=0;
HRESULT blurLastResult=S_OK;
std::shared_ptr<blur_snapshot::Snapshot> blurSnapshot;
HANDLE blurSnapshotThread{};
desktop_blur::ComPtr<desktop_blur::C::ICompositionGraphicsDevice> blurStreamGraphics;
struct ColorSurface { desktop_blur::Engine::Surface composition; wallpaper_layer::Layer layer; RECT rect{},safe{}; bool clipped=false,includeIcons=false,occluded=false; };
std::vector<ColorSurface> colorSurfaces;
focus_animation::Transition colorTransition;
HANDLE colorAnimationTick{},colorPreviewProcess{},wallpaperProcess{};
DWORD colorPreviewClient=0,wallpaperCaptureClient=0;
bool colorTimerArmed=false,colorHostPending=false;
HRESULT colorLastResult=S_OK;
// Opt-in diagnostics only. Keep samples in memory during the animation and
// write once at rest, so tracing cannot stall each frame with disk I/O.
bool traceAnimation=false, traceFileOutput=true;
struct FrameTrace { double tick, value, submitMs; bool target, visible; };
std::vector<FrameTrace> frameTrace;
double lastSubmitMs=0;
double ClockMs() {
    static const double ticksPerMs=[] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return f.QuadPart/1000.0; }();
    LARGE_INTEGER counter{}; QueryPerformanceCounter(&counter);
    return counter.QuadPart/ticksPerMs;
}
struct IconMask {
    RECT rect{};
    int width=0, height=0;
    std::vector<unsigned char> bits;
    bool At(int x,int y) const {
        x-=rect.left; y-=rect.top;
        if(x<0||y<0||x>=width||y>=height) return false;
        size_t i=(size_t)y*width+x;
        return (bits[i/8] & (1u<<(i%8)))!=0;
    }
};
IconMask iconMask;
struct IconMaskCapture {
    HWND window{};
    RECT rect{};
    DWORD owner=0;
    std::atomic<bool> cancelled{false};
    bool succeeded=false;
    IconMask result;
};
using IconMaskReader=bool (*)(IconMaskCapture&);
std::shared_ptr<IconMaskCapture> iconCapture;
std::shared_ptr<IconMaskCapture> readyIconCapture;
HANDLE iconCaptureThread{};
ULONGLONG iconCaptureDeadline=0;
HWND iconMaskWindow{};
bool waitingForInitialIconMask=false;
constexpr DWORD IconCaptureTimeoutMs=1500;
// 设置窗口的预览需要同一份图标遮罩。遮罩放在命名共享内存里，
// 只暴露每像素 1 位的掩码和它的屏幕矩形，不含任何屏幕图像；
// 预览端只做采样，判定逻辑只有 icon_mask.h 这一份实现。
struct IconMaskShare {
    uint32_t magic, version, width, height, bytes;
    int32_t left, top;
    uint64_t generation;
};
constexpr uint32_t IconMaskMagic=0x314D494Eu; // "NIM1"
// 布局同时被设置窗口按裸偏移读取，改动必须与 DesktopSnapshot.cs 同步。
static_assert(sizeof(IconMaskShare)==40,"icon mask header layout");
static_assert(offsetof(IconMaskShare,bytes)==16,"icon mask byte count offset");
static_assert(offsetof(IconMaskShare,left)==20,"icon mask origin offset");
static_assert(offsetof(IconMaskShare,generation)==32,"icon mask generation offset");
HANDLE iconMaskMapping{};
void* iconMaskView{};
size_t iconMaskCapacity=0;
const wchar_t* iconMaskShareName=L"Local\\Nocturne.IconMask.v1";
std::wstring configDir, configFile;

void TraceFrame(double value) {
    if(!traceAnimation || frameTrace.size()>=4096) return;
    bool visible=!surfaces.empty()&&IsWindowVisible(surfaces.front().hwnd);
    frameTrace.push_back({ClockMs(),value,lastSubmitMs,transition.Target(),visible});
}
void FlushFrameTrace() {
    if(frameTrace.empty()||!traceFileOutput) return;
    FILE* file=_wfopen((configDir+L"\\animation-trace.csv").c_str(),L"a");
    if(file) {
        for(const auto& frame:frameTrace)
            std::fprintf(file,"%.3f,%d,%.6f,1.000000,%.6f,%d,%.4f\n",
                frame.tick,frame.target,frame.value,
                focus_animation::Opacity(frame.value),frame.visible,frame.submitMs);
        std::fclose(file);
    }
    frameTrace.clear();
}

double Alpha(const Params& p, double x, double y) {
    double dx=(x-p.cx)*2/p.shape, dy=(y-p.cy)*2;
    double t=std::clamp((std::sqrt(dx*dx+dy*dy)-p.radius)/p.feather,0.0,1.0);
    return p.opacity*t*t*(3-2*t);
}
void InitializePaths() {
    PWSTR path{};
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&path))) {
        configDir=std::wstring(path)+L"\\Nocturne"; CoTaskMemFree(path);
    } else { wchar_t temp[MAX_PATH]; GetTempPathW(MAX_PATH,temp); configDir=std::wstring(temp)+L"Nocturne"; }
    CreateDirectoryW(configDir.c_str(),nullptr); configFile=configDir+L"\\settings.ini";
}
void Status(const wchar_t* message,bool acknowledgeApply=true) {
    HANDLE file=CreateFileW((configDir+L"\\status.txt").c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file!=INVALID_HANDLE_VALUE) {
        int length=WideCharToMultiByte(CP_UTF8,0,message,-1,nullptr,0,nullptr,nullptr);
        std::vector<char> bytes(length); WideCharToMultiByte(CP_UTF8,0,message,-1,bytes.data(),length,nullptr,nullptr);
        DWORD written; WriteFile(file,bytes.data(),length-1,&written,nullptr); CloseHandle(file);
    }
    if(acknowledgeApply&&appliedEvent) SetEvent(appliedEvent);
}
double ReadNumber(const wchar_t* key,double fallback,double low,double high) {
    wchar_t buffer[80],*end{}; GetPrivateProfileStringW(L"vignette",key,L"",buffer,80,configFile.c_str());
    double value=wcstod(buffer,&end);
    return end!=buffer && *end==0 && std::isfinite(value) ? std::clamp(value,low,high) : fallback;
}
bool ParseHexColor(const wchar_t* text,unsigned char& red,unsigned char& green,unsigned char& blue) {
    if(!text) return false;
    if(*text==L'#') ++text;
    unsigned char bytes[3]{};
    for(int i=0;i<3;++i) {
        int high=-1,low=-1;
        for(int bit=0;bit<2;++bit) {
            wchar_t c=text[i*2+bit];
            int digit=c>=L'0'&&c<=L'9'?c-L'0':c>=L'a'&&c<=L'f'?c-L'a'+10:c>=L'A'&&c<=L'F'?c-L'A'+10:-1;
            if(digit<0) return false;
            if(bit==0) high=digit; else low=digit;
        }
        bytes[i]=static_cast<unsigned char>((high<<4)|low);
    }
    if(text[6]!=0) return false;
    red=bytes[0];green=bytes[1];blue=bytes[2];
    return true;
}
// 启动与重载时各探测一次：只读注册表与显示设置，不创建窗口、不留轮询。
struct MonitorScan {
    int count=0;
    UINT firstDpi=96;
    bool mixed=false;
    std::uint64_t pixels=0;
    capabilities::Info* info=nullptr;
    HRESULT(WINAPI* getDpi)(HMONITOR,UINT,UINT*,UINT*)=nullptr;
};
BOOL CALLBACK ScanMonitor(HMONITOR monitor,HDC,LPRECT,LPARAM data) {
    auto& scan=*reinterpret_cast<MonitorScan*>(data);
    MONITORINFOEXW details{}; details.cbSize=sizeof(details);
    if(!GetMonitorInfoW(monitor,&details)) return TRUE;
    const long width=details.rcMonitor.right-details.rcMonitor.left;
    const long height=details.rcMonitor.bottom-details.rcMonitor.top;
    if(width<=0||height<=0) return TRUE;
    scan.pixels+=static_cast<std::uint64_t>(width)*static_cast<std::uint64_t>(height);
    UINT x=96,y=96;
    if(scan.getDpi&&scan.getDpi(monitor,0,&x,&y)==S_OK) {
        if(scan.count>0&&x!=scan.firstDpi) scan.mixed=true;
        if(scan.count==0) scan.firstDpi=x;
    }
    ++scan.count;
    return TRUE;
}
capabilities::Info DetectCapabilities() {
    capabilities::Info info;
    using RtlGetVersionFn=LONG(WINAPI*)(OSVERSIONINFOW*);
    auto rtl=reinterpret_cast<RtlGetVersionFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"RtlGetVersion"));
    OSVERSIONINFOW version{sizeof(version)};
    info.composition=rtl&&rtl(&version)==0&&version.dwBuildNumber>=22000;
    info.transparency=desktop_blur::TransparencyAllowed();
    MonitorScan scan;
    scan.info=&info;
    HMODULE shcore=LoadLibraryW(L"Shcore.dll");
    if(shcore) scan.getDpi=reinterpret_cast<HRESULT(WINAPI*)(HMONITOR,UINT,UINT*,UINT*)>(
        reinterpret_cast<void*>(GetProcAddress(shcore,"GetDpiForMonitor")));
    EnumDisplayMonitors(nullptr,nullptr,ScanMonitor,reinterpret_cast<LPARAM>(&scan));
    if(shcore) FreeLibrary(shcore);
    info.monitors=scan.count>0?scan.count:1;
    info.pixels=scan.pixels;
    info.mixedDpi=scan.mixed;
    DEVMODEW mode{}; mode.dmSize=sizeof(mode);
    if(EnumDisplaySettingsExW(nullptr,ENUM_CURRENT_SETTINGS,&mode,0)&&mode.dmDisplayFrequency>1)
        info.refreshHz=static_cast<int>(mode.dmDisplayFrequency);
    return info;
}
void WriteIntSetting(const wchar_t* file,const wchar_t* key,int value) {
    wchar_t text[16]{};
    swprintf(text,16,L"%d",value);
    WritePrivateProfileStringW(L"capabilities",key,text,file);
}
void WriteCapabilitiesFile(const capabilities::Info& info,int tier,bool explicitTier) {
    // 与 settings.ini 同目录：设置界面按同一位置读取，测试沙盒也天然隔离。
    const size_t slash=configFile.find_last_of(L'\\');
    const std::wstring directory=slash==std::wstring::npos?configFile:configFile.substr(0,slash);
    const std::wstring file=directory+L"\\capabilities.ini";
    WriteIntSetting(file.c_str(),L"composition",info.composition?1:0);
    WriteIntSetting(file.c_str(),L"transparency",info.transparency?1:0);
    WriteIntSetting(file.c_str(),L"monitors",info.monitors);
    WriteIntSetting(file.c_str(),L"refreshHz",info.refreshHz);
    wchar_t pixels[24]{};
    swprintf(pixels,24,L"%llu",static_cast<unsigned long long>(info.pixels));
    WritePrivateProfileStringW(L"capabilities",L"pixels",pixels,file.c_str());
    WriteIntSetting(file.c_str(),L"mixedDpi",info.mixedDpi?1:0);
    WriteIntSetting(file.c_str(),L"recommended",static_cast<int>(capabilities::Recommend(info)));
    WriteIntSetting(file.c_str(),L"selected",tier);
    WriteIntSetting(file.c_str(),L"override",explicitTier?1:0);
}
// 规则闸门只在整个窗口状态更新入口处生效；默认关闭时不产生任何额外进程查询。
bool ForegroundProcessName(wchar_t* buffer,unsigned length) {
    buffer[0]=0;
    HWND foreground=GetForegroundWindow();
    if(!foreground) return false;
    DWORD pid=0; GetWindowThreadProcessId(GetAncestor(foreground,GA_ROOT),&pid);
    if(!pid) return false;
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process) return false;
    wchar_t path[32768]{}; DWORD size=32768;
    bool named=false;
    if(QueryFullProcessImageNameW(process,0,path,&size)) {
        const wchar_t* file=wcsrchr(path,L'\\'); file=file?file+1:path;
        wcsncpy(buffer,file,length-1);
        buffer[length-1]=0;
        named=buffer[0]!=0;
    }
    CloseHandle(process);
    return named;
}
bool RuleAllowsForeground() {
    if(params.ruleMode==app_rules::Off) return true;
    wchar_t name[128]{};
    ForegroundProcessName(name,128);
    return app_rules::Allows(params.ruleMode,params.rules,name);
}
void ApplyHotkeys() {
    static bool registered=false;
    if(registered) { UnregisterHotKey(controller,1); registered=false; }
    if(!controller||params.hotkeyPause.empty()) return;
    hotkey_config::Hotkey parsed;
    if(hotkey_config::Parse(params.hotkeyPause.c_str(),parsed)
        &&RegisterHotKey(controller,1,parsed.modifiers,parsed.key)) { registered=true; return; }
    Status((std::wstring(L"热键注册失败：")+params.hotkeyPause+L"，可能已被其他程序占用").c_str());
}
void Load() {
    params.opacity=ReadNumber(L"opacity",.68,0,1);
    params.radius=ReadNumber(L"radius",.48,.05,1.5);
    params.feather=ReadNumber(L"feather",.65,.05,1.5); params.shape=ReadNumber(L"shape",1,.3,2.5);
    params.cx=ReadNumber(L"centerX",.5,0,1); params.cy=ReadNumber(L"centerY",.5,0,1);
    params.tint=(int)ReadNumber(L"tint",0,0,2);
    params.curve=(int)ReadNumber(L"vignetteCurve",vignette_curve::SmoothStep,0,vignette_curve::Count-1);
    wchar_t color[16]{};
    GetPrivateProfileStringW(L"vignette",L"tintColor",L"",color,16,configFile.c_str());
    params.customTint=ParseHexColor(color,params.customR,params.customG,params.customB);
    params.primary=ReadNumber(L"primaryOnly",0,0,1)==1;
    params.darkenIcons=ReadNumber(L"darkenIcons",0,0,1)==1;
    params.focusOnly=ReadNumber(L"focusOnly",0,0,1)==1;
    auto vignetteSpeed=static_cast<focus_animation::Speed>(static_cast<int>(ReadNumber(L"vignetteSpeed",static_cast<int>(focus_animation::Speed::Balanced),0,2)));
    const wchar_t* durationKeys[]={L"vignetteFastMs",L"vignetteBalancedMs",L"vignetteElegantMs"};
    params.animationDurationMs=static_cast<int>(ReadNumber(durationKeys[static_cast<int>(vignetteSpeed)],
        focus_animation::Transition::FullDurationMs(vignetteSpeed),0,focus_animation::Transition::MaxDurationMs));
    params.blurEnabled=ReadNumber(L"blurEnabled",0,0,1)==1;
    const bool legacyFreeze=ReadNumber(L"blurFreezeAfterFade",0,0,1)==1;
    const double legacyMode=ReadNumber(L"blurMode",legacyFreeze?2:-1,0,2);
    // performanceTier=-1 自动，0..2 显式；非法或越界值一律回落自动，不得钳成显式档。
    const double tierRaw=ReadNumber(L"performanceTier",-1,-HUGE_VAL,HUGE_VAL);
    params.tier=tierRaw==static_cast<double>(static_cast<int>(tierRaw))
        &&capabilities::IsExplicitTier(static_cast<int>(tierRaw))?static_cast<int>(tierRaw):-1;
    params.tierExplicit=capabilities::IsExplicitTier(params.tier);
    params.capabilitiesInfo=DetectCapabilities();
    const capabilities::Tier selected=params.tierExplicit
        ?static_cast<capabilities::Tier>(params.tier):capabilities::Recommend(params.capabilitiesInfo);
    wchar_t rateProbe[8]{};
    GetPrivateProfileStringW(L"vignette",L"blurRenderRate",L"",rateProbe,8,configFile.c_str());
    // 显式写的 blurRenderRate 永远赢；缺省时按档位取默认，未识别档位回落引擎默认。
    params.blurRenderRate=rateProbe[0]
        ?blur_snapshot::ResolveRenderRate(ReadNumber(L"blurRenderRate",-2,-HUGE_VAL,HUGE_VAL),legacyMode)
        :static_cast<blur_snapshot::RenderRate>(capabilities::TierRate(selected));
    WriteCapabilitiesFile(params.capabilitiesInfo,
        params.tierExplicit?params.tier:static_cast<int>(selected),params.tierExplicit);
    // 按应用规则与热键：语义见 app_rules.h；非法档位值一律回落关闭，不得钳成显式档。
    const double ruleRaw=ReadNumber(L"ruleMode",0,-HUGE_VAL,HUGE_VAL);
    params.ruleMode=ruleRaw==static_cast<double>(static_cast<int>(ruleRaw))
        &&static_cast<int>(ruleRaw)>=0&&static_cast<int>(ruleRaw)<app_rules::ModeCount
        ?static_cast<int>(ruleRaw):0;
    wchar_t apps[1024]{};
    GetPrivateProfileStringW(L"vignette",L"ruleApps",L"",apps,1024,configFile.c_str());
    app_rules::ParseList(apps,params.rules);
    wchar_t hotkey[64]{};
    GetPrivateProfileStringW(L"vignette",L"hotkeyPause",L"",hotkey,64,configFile.c_str());
    params.hotkeyPause=hotkey;
    ApplyHotkeys();
    params.blurRadius=ReadNumber(L"blurRadius",12,0,48);
    params.saturationEnabled=ReadNumber(L"saturationEnabled",0,0,1)==1;
    params.saturation=ReadNumber(L"saturation",40,0,100);
    // This user-selected effect must not silently disappear when Windows'
    // unrelated client-area animations are disabled. Never change that setting.
}
enum class ForegroundKind { Desktop, Application, Transient };
ForegroundKind ClassifyForeground(HWND foreground) {
    if(!foreground || !IsWindow(foreground)) return ForegroundKind::Transient;
    HWND root=GetAncestor(foreground,GA_ROOT);
    if(root==desktop || foreground==icons || foreground==iconList || root==GetShellWindow() || root==GetDesktopWindow())
        return ForegroundKind::Desktop;
    wchar_t name[128]{}; GetClassNameW(root,name,128);
    if(wcscmp(name,L"Progman")==0||wcscmp(name,L"WorkerW")==0) return ForegroundKind::Desktop;
    for(const auto* transient:{L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd",L"NotifyIconOverflowWindow",
        L"TopLevelWindowForOverflowXamlIsland",L"XamlExplorerHostIslandWindow",L"#32768",
        L"MultitaskingViewFrame",L"TaskListThumbnailWnd",L"Nocturne.Controller",L"Nocturne.Surface",L"Nocturne.BlurSurface"})
        if(wcscmp(name,transient)==0) return ForegroundKind::Transient;
    DWORD pid=0; GetWindowThreadProcessId(root,&pid);
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(process) {
        wchar_t path[32768]{}; DWORD length=32768;
        bool shell=false;
        if(QueryFullProcessImageNameW(process,0,path,&length)) {
            const wchar_t* file=wcsrchr(path,L'\\'); file=file?file+1:path;
            for(const auto* host:{L"StartMenuExperienceHost.exe",L"SearchHost.exe",L"SearchApp.exe",L"ShellExperienceHost.exe"})
                if(_wcsicmp(file,host)==0) { shell=true; break; }
        }
        CloseHandle(process);
        if(shell) return ForegroundKind::Transient;
    }
    // File Explorer windows are applications, not the desktop itself.
    return ForegroundKind::Application;
}
bool IsApplicationCandidate(HWND hwnd) {
    if(!IsWindowVisible(hwnd)||IsIconic(hwnd)||GetAncestor(hwnd,GA_ROOT)!=hwnd) return false;
    LONG_PTR extended=GetWindowLongPtrW(hwnd,GWL_EXSTYLE);
    if(extended&(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE)) return false;
    DWORD cloaked=0;
    if(SUCCEEDED(DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&cloaked,sizeof(cloaked)))&&cloaked) return false;
    RECT rect{},intersection{},screen{GetSystemMetrics(SM_XVIRTUALSCREEN),GetSystemMetrics(SM_YVIRTUALSCREEN),0,0};
    screen.right=screen.left+GetSystemMetrics(SM_CXVIRTUALSCREEN);
    screen.bottom=screen.top+GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if(!GetWindowRect(hwnd,&rect)||!IntersectRect(&intersection,&rect,&screen)) return false;
    return true;
}
bool IsApplicationWindow(HWND hwnd) {
    return IsApplicationCandidate(hwnd)&&ClassifyForeground(hwnd)==ForegroundKind::Application;
}
BOOL CALLBACK FindApplicationWindow(HWND hwnd,LPARAM data) {
    if(!IsApplicationWindow(hwnd)) return TRUE;
    *reinterpret_cast<bool*>(data)=true;
    return FALSE;
}
bool HasApplicationWindow() {
    bool found=false;
    EnumWindows(FindApplicationWindow,reinterpret_cast<LPARAM>(&found));
    return found;
}
struct WindowState { ForegroundKind kind; bool hasWindows; };
WindowState ReadWindowState(HWND foreground) {
    ForegroundKind kind=ClassifyForeground(foreground);
    // A valid foreground app already proves window presence. Share its
    // classification within this update, with no persistent HWND/PID cache.
    bool application=kind==ForegroundKind::Application&&IsApplicationCandidate(GetAncestor(foreground,GA_ROOT));
    if(kind==ForegroundKind::Application&&!application) kind=ForegroundKind::Transient;
    return {kind,application||HasApplicationWindow()};
}
void TraceWindowState(const char* reason) {
    if(!traceAnimation) return;
    HWND foreground=GetForegroundWindow();
    wchar_t name[128]{}; GetClassNameW(foreground,name,128);
    FILE* file=_wfopen((configDir+L"\\animation-diagnostics.txt").c_str(),L"a");
    if(file) {
        std::fprintf(file,"%llu %s opacity=%.3f windowsOnly=%d applicationWindows=%d foreground=%p root=%p desktop=%p kind=%d class=%ls target=%d paused=%d\n",
            (unsigned long long)GetTickCount64(),reason,params.opacity,params.focusOnly,HasApplicationWindow(),foreground,
            GetAncestor(foreground,GA_ROOT),desktop,(int)ClassifyForeground(foreground),name,transition.Target(),paused);
        std::fclose(file);
    }
}
BOOL CALLBACK FindDesktop(HWND hwnd,LPARAM) {
    HWND view=FindWindowExW(hwnd,nullptr,L"SHELLDLL_DefView",nullptr);
    if(view) { icons=view; desktop=hwnd; return FALSE; }
    return TRUE;
}
bool LocateDesktop() {
    desktop=nullptr; icons=nullptr; EnumWindows(FindDesktop,0);
    if(!desktop || !icons) return false;
    wchar_t name[80]{}; GetClassNameW(desktop,name,80);
    iconList=FindWindowExW(icons,nullptr,L"SysListView32",nullptr);
    return wcscmp(name,L"Progman")==0 || wcscmp(name,L"WorkerW")==0;
}
// 图标单元格：新版 Explorer 的图标视图在同一张表面里既画壁纸又画图标，
// 只能在 Shell 报告的单元格内部区分内容，所以先向 Explorer 取一次布局。
// 布局取不到时遮罩为空：暗角照常绘制，图标随之变暗，而不是拒绝整块效果。
bool ReadIconCells(const IconMaskCapture& capture,std::vector<icon_mask::Cell>& cells) {
    cells.clear();
    const HWND window=capture.window;
    const auto canQuery=[&] {
        DWORD pid=0;
        return !capture.cancelled.load()&&GetWindowThreadProcessId(window,&pid)&&
            pid==capture.owner&&!IsHungAppWindow(window);
    };
    if(!canQuery()) return false;
    // Only the worker waits for Explorer. Keep the remote buffer alive until
    // each pointer-bearing ListView message actually returns.
    SetLastError(ERROR_SUCCESS);
    const auto count=SendMessageW(window,LVM_GETITEMCOUNT,0,0);
    if(count<0||count>4096||GetLastError()==ERROR_ACCESS_DENIED||!canQuery()) return false;
    if(count==0) return true;
    struct RemoteBuffer {
        HANDLE process{};
        void* address{};
        ~RemoteBuffer() {
            if(address) VirtualFreeEx(process,address,0,MEM_RELEASE);
            if(process) CloseHandle(process);
        }
    } buffer;
    buffer.process=OpenProcess(PROCESS_VM_OPERATION|PROCESS_VM_READ|PROCESS_VM_WRITE,FALSE,capture.owner);
    if(!buffer.process) return false;
    buffer.address=VirtualAllocEx(buffer.process,nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    if(!buffer.address) return false;
    const HANDLE process=buffer.process;
    void* const remote=buffer.address;
    // 图标索引与标签文字一次取回：字形回退需要它们，正常路径不用也不额外通信。
    const auto QueryItem=[&](int index,icon_mask::Cell& cell) {
        if(!canQuery()) return false;
        constexpr int TextCapacity=128;
        LVITEMW item{};
        item.mask=LVIF_IMAGE|LVIF_TEXT;
        item.iItem=index;
        item.cchTextMax=TextCapacity;
        item.pszText=reinterpret_cast<LPWSTR>(static_cast<char*>(remote)+sizeof(LVITEMW));
        if(!WriteProcessMemory(process,remote,&item,sizeof(item),nullptr)) return false;
        if(!SendMessageW(window,LVM_GETITEMW,0,reinterpret_cast<LPARAM>(remote))||!canQuery()) return false;
        LVITEMW answer{};
        if(!ReadProcessMemory(process,remote,&answer,sizeof(answer),nullptr)) return false;
        cell.image=answer.iImage;
        wchar_t text[TextCapacity]{};
        if(ReadProcessMemory(process,item.pszText,text,sizeof(text)-sizeof(wchar_t),nullptr)) cell.text.assign(text);
        return true;
    };
    const auto Query=[&](int index,int code,RECT& answer) {
        if(!canQuery()) return false;
        RECT request{code,0,0,0};
        if(!WriteProcessMemory(process,remote,&request,sizeof(request),nullptr)) return false;
        if(!SendMessageW(window,LVM_GETITEMRECT,static_cast<WPARAM>(index),
            reinterpret_cast<LPARAM>(remote))||!canQuery()) return false;
        return ReadProcessMemory(process,remote,&answer,sizeof(answer),nullptr)!=FALSE;
    };
    bool complete=true;
    for(int index=0;index<count;++index) {
        icon_mask::Cell cell;
        if(!Query(index,LVIR_BOUNDS,cell.bounds)) { complete=false; break; }
        if(cell.bounds.right>cell.bounds.left && cell.bounds.bottom>cell.bounds.top) {
            if(!Query(index,LVIR_LABEL,cell.label)) cell.label={};
            QueryItem(index,cell);
            cells.push_back(std::move(cell));
        }
        if(!canQuery()) { complete=false; break; }
    }
    if(!complete) cells.clear();
    return complete;
}
void ReleaseIconMaskShare() {
    if(iconMaskView) { UnmapViewOfFile(iconMaskView); iconMaskView=nullptr; }
    if(iconMaskMapping) { CloseHandle(iconMaskMapping); iconMaskMapping=nullptr; }
    iconMaskCapacity=0;
}
// 遮罩是只读数据，跨进程共享比在设置窗口里重做一遍判定更省。
// 换代次序固定：先作废旧代次并写完内容，最后提交新代次。
bool PublishIconMask(const IconMask& mask) {
    const size_t payload=mask.bits.size();
    const size_t total=sizeof(IconMaskShare)+payload;
    if(!iconMaskMapping || iconMaskCapacity<total) {
        ReleaseIconMaskShare();
        const ULONGLONG size=static_cast<ULONGLONG>(total);
        HANDLE mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,
            static_cast<DWORD>(size>>32),static_cast<DWORD>(size),iconMaskShareName);
        if(!mapping) return false;
        void* view=MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,total);
        if(!view) { CloseHandle(mapping); return false; }
        iconMaskMapping=mapping; iconMaskView=view; iconMaskCapacity=total;
        ZeroMemory(view,total);
    }
    auto* header=static_cast<IconMaskShare*>(iconMaskView);
    header->magic=0;
    MemoryBarrier();
    if(payload) memcpy(header+1,mask.bits.data(),payload);
    header->version=1;
    header->width=static_cast<uint32_t>(mask.width); header->height=static_cast<uint32_t>(mask.height);
    header->bytes=static_cast<uint32_t>(payload);
    header->left=mask.rect.left; header->top=mask.rect.top;
    ++header->generation;
    MemoryBarrier();
    header->magic=IconMaskMagic;
    return true;
}
bool ReadIconCaptureRect(HWND window,RECT& rect) {
    RECT client{};
    POINT origin{};
    if(!window||!IsWindowVisible(window)||!GetClientRect(window,&client)||!ClientToScreen(window,&origin)) return false;
    rect={origin.x,origin.y,origin.x+client.right,origin.y+client.bottom};
    return true;
}
bool ReadIconMask(IconMaskCapture& job) {
    auto& mask=job.result;
    mask.rect=job.rect;
    mask.width=job.rect.right-job.rect.left;
    mask.height=job.rect.bottom-job.rect.top;
    const size_t count=static_cast<size_t>(mask.width)*mask.height;
    // At most one outstanding screenshot, capped at 128 MiB even if Explorer stalls.
    if(mask.width<1||mask.height<1||count>32u*1024u*1024u) return false;
    std::vector<icon_mask::Cell> cells;
    if(!ReadIconCells(job,cells)||job.cancelled.load()) return false;
    if(cells.empty()) return true;
    // 客户端区对齐到位图左上角；单元格与截图使用同一坐标系。
    Bitmap capture;
    if(!capture.Create(mask.width,mask.height)) return false;
    ZeroMemory(capture.pixels,count*sizeof(uint32_t));
    if(job.cancelled.load()||!PrintWindow(job.window,capture.dc,3)||job.cancelled.load()) return false;
    std::vector<size_t> unresolved;
    icon_mask::Segment(mask.bits,mask.width,mask.height,capture.pixels,cells,&unresolved);
    icon_glyph::Resolve(mask.bits,mask.width,mask.height,capture.pixels,cells,unresolved,
        static_cast<int>(GetDpiForWindow(job.window)));
    return !job.cancelled.load();
}
struct IconCaptureWork {
    std::shared_ptr<IconMaskCapture> job;
    IconMaskReader read;
};
unsigned __stdcall RunIconCapture(void* context) {
    std::unique_ptr<IconCaptureWork> work(static_cast<IconCaptureWork*>(context));
    const HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    try { work->job->succeeded=work->read(*work->job); }
    catch(...) { work->job->succeeded=false; }
    if(SUCCEEDED(com)) CoUninitialize();
    return 0;
}
void CancelIconCapture() {
    if(iconCapture) iconCapture->cancelled.store(true);
    iconCaptureDeadline=0;
    readyIconCapture.reset();
    waitingForInitialIconMask=false;
}
bool StartIconCapture(IconMaskReader read=ReadIconMask) {
    if(iconCaptureThread) return false;
    try {
        auto job=std::make_shared<IconMaskCapture>();
        job->window=iconList;
        if(!ReadIconCaptureRect(job->window,job->rect)||!GetWindowThreadProcessId(job->window,&job->owner)) return false;
        auto* work=new IconCaptureWork{job,read};
        const auto thread=_beginthreadex(nullptr,0,RunIconCapture,work,0,nullptr);
        if(!thread) { delete work; return false; }
        iconCaptureThread=reinterpret_cast<HANDLE>(thread);
        iconCapture=std::move(job);
        iconCaptureDeadline=GetTickCount64()+IconCaptureTimeoutMs;
        return true;
    } catch(const std::bad_alloc&) { return false; }
}
void DropSurface(Surface& s) {
    if(IsWindow(s.hwnd)) DestroyWindow(s.hwnd);
    s.hwnd=nullptr; s.uploaded=false; s.opacity=0;
}
void StopAnimation() {
    if(animationTick) { CancelWaitableTimer(animationTick); CloseHandle(animationTick); animationTick=nullptr; }
    animationTimerArmed=false;
}
void StopBlurAnimation() {
    if(blurAnimationTick) { CancelWaitableTimer(blurAnimationTick); CloseHandle(blurAnimationTick); blurAnimationTick=nullptr; }
    blurTimerArmed=false;
}
void ClearBlur() {
    blurPreviewSettling=false;streamFallback=false;
    if(controller) KillTimer(controller,9);
    if(blurEngine) for(auto& color:colorSurfaces)
        if(color.composition.colorInput&&FAILED(blurEngine->SetColorInput(color.composition,{})))
            blurEngine->SetSampling(color.composition,false);
    if(blurSnapshot) blurSnapshot->Cancel();
    blurStreamGraphics.Reset();
    if(blurPreviewProcess) { CloseHandle(blurPreviewProcess); blurPreviewProcess=nullptr; }
    blurPreviewClient=0;
    StopBlurAnimation(); blurTransition.Reset(false);
    for(auto& s:blurSurfaces) s.composition.Reset();
    blurSurfaces.clear();
}
void StopColorAnimation() {
    if(colorAnimationTick) { CancelWaitableTimer(colorAnimationTick); CloseHandle(colorAnimationTick); colorAnimationTick=nullptr; }
    colorTimerArmed=false;
}
void ClearColor() {
    StopColorAnimation(); colorTransition.Reset(false);
    if(colorPreviewProcess) { CloseHandle(colorPreviewProcess); colorPreviewProcess=nullptr; }
    if(wallpaperProcess) { CloseHandle(wallpaperProcess); wallpaperProcess=nullptr; }
    colorPreviewClient=0;
    for(auto& s:colorSurfaces) s.composition.Reset();
    colorSurfaces.clear();
}
void Clear() {
    StopAnimation();ClearColor();ClearBlur();
    wallpaperCaptureClient=0;if(controller) KillTimer(controller,7);
    FlushFrameTrace();for(auto& s:surfaces) DropSurface(s);surfaces.clear();
}
bool WindowAbove(HWND above,HWND below) {
    if(!above||!below||above==below) return false;
    for(HWND next=GetWindow(above,GW_HWNDNEXT);next;next=GetWindow(next,GW_HWNDNEXT))
        if(next==below) return true;
    return false;
}
bool DesktopPlacementCurrent(HWND window,const RECT& rect,HWND above=nullptr) {
    if(!IsWindowVisible(window)||GetWindow(window,GW_OWNER)!=desktop||
       (GetWindowLongPtrW(window,GWL_EXSTYLE)&WS_EX_TOPMOST)) return false;
    RECT actual{};
    if(!GetWindowRect(window,&actual)||!EqualRect(&actual,&rect)) return false;
    if(above&&!WindowAbove(above,window)) return false;
    // Do not restack a live backdrop just because a timer or foreground event
    // arrived. Changing its DWM sampling boundary can invalidate the backdrop
    // even when the requested coordinates and order did not actually change.
    for(HWND below=GetWindow(window,GW_HWNDNEXT);below;below=GetWindow(below,GW_HWNDNEXT)) {
        if(below==desktop) return true;
        if(IsApplicationWindow(below)||blur_bounds::IsTaskbar(below)) return false;
    }
    return false;
}
bool PlaceDesktopPopup(HWND window,const RECT& rect,bool visible,HWND above=nullptr) {
    if(!visible) { if(IsWindowVisible(window)) ShowWindow(window,SW_HIDE); return true; }
    if(!IsWindow(window)||!IsWindow(desktop)) return false;
    // A relative anchor is permitted only for OUR desktop effect, never an
    // application HWND that may belong to an elevated/foreign process.
    if(above) {
        DWORD pid=0;GetWindowThreadProcessId(above,&pid);
        if(pid!=GetCurrentProcessId()||!DesktopPlacementCurrent(above,rect)) return false;
    }
    if(DesktopPlacementCurrent(window,rect,above)) return true;
    if(GetWindow(window,GW_OWNER)!=desktop) {
        SetLastError(ERROR_SUCCESS);
        if(!SetWindowLongPtrW(window,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(desktop))&&GetLastError()!=ERROR_SUCCESS) return false;
    }
    return SetWindowPos(window,above?above:HWND_BOTTOM,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,
        SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_SHOWWINDOW)!=FALSE;
}
bool PositionSurface(Surface& s, bool show) {
    if(!s.hwnd) return true;
    // A foreign insert-after HWND can belong to an elevated tool (e.g. PixPin),
    // making SetWindowPos fail with ERROR_ACCESS_DENIED. Own our popup by the
    // desktop instead: Windows keeps owned windows above their owner, so
    // HWND_BOTTOM puts us just above the desktop and below ordinary apps.
    // Only change OUR window; never reposition Explorer or a foreign app.
    // HWND_BOTTOM also clears an accidental topmost flag. Do not move or
    // activate the owner, and do not promote the overlay to HWND_TOP on failure.
    // Protect the original icon pixels BEFORE the whole-desktop Gaussian.
    // A sharp icon-shaped hole must never be drawn over already blurred icons.
    HWND blurAbove=nullptr,frozenBelow=nullptr;
    for(const auto& blur:blurSurfaces)
        if(EqualRect(&s.rect,&blur.rect)&&DesktopPlacementCurrent(blur.composition.hwnd,blur.rect)) {
            if(blur.composition.frozen) frozenBelow=blur.composition.hwnd;
            else blurAbove=blur.composition.hwnd;
            break;
        }
    if(!PlaceDesktopPopup(s.hwnd,s.rect,show&&!paused&&!capturingPreview&&(transition.Target()||animationTimerArmed),blurAbove)) return false;
    if(frozenBelow&&IsWindowVisible(s.hwnd)&&!PlaceDesktopPopup(frozenBelow,s.rect,true,s.hwnd)) return false;
    // Whole-desktop color belongs BELOW the vignette (preserving its tint),
    // which in turn belongs below blur. A newly shown vignette may initially
    // be at the shell bottom; repair only an actually inverted pair.
    if(IsWindowVisible(s.hwnd)) for(auto& color:colorSurfaces)
        if(color.includeIcons&&EqualRect(&s.rect,&color.rect)&&IsWindowVisible(color.composition.hwnd)&&WindowAbove(color.composition.hwnd,s.hwnd))
            if(!PlaceDesktopPopup(color.composition.hwnd,color.rect,true,s.hwnd)) return false;
    return true;
}
bool ProtectBlurTaskbar(BlurSurface& s) {
    RECT safe=blur_bounds::DesktopArea(s.rect);
    if(s.protectionValid&&EqualRect(&safe,&s.protectedArea)) return true;
    if(!blurEngine||FAILED(blurEngine->Clip(s.composition,s.rect,safe))) return false;
    HRGN region=CreateRectRgn(safe.left-s.rect.left,safe.top-s.rect.top,safe.right-s.rect.left,safe.bottom-s.rect.top);
    if(!region) return false;
    if(!SetWindowRgn(s.composition.hwnd,region,FALSE)) { DeleteObject(region); return false; }
    // SetWindowRgn owns the region on success. Both HWND and visual are clipped.
    s.protectedArea=safe; s.protectionValid=true;
    return true;
}
bool PositionColorSurfaces();
bool PositionBlurSurfaces() {
    for(auto& s:blurSurfaces) {
        if(!ProtectBlurTaskbar(s)) { ShowWindow(s.composition.hwnd,SW_HIDE); return false; }
        HWND window=s.composition.hwnd;
        bool visible=render_budget::ShouldSample(!s.stillUnavailable,
            !paused&&!capturingPreview&&(blurTransition.Target()||blurTimerArmed),s.occluded);
        // Remove the actual backdrop graph when hidden/fully occluded. Keeping
        // only opacity=0 still leaves a live source in the retained visual tree.
        if(!visible) {
            if(!PlaceDesktopPopup(window,s.rect,false)) return false;
            if(!blurEngine||FAILED(blurEngine->SetSampling(s.composition,false))) return false;
            continue;
        }
        if(!blurEngine||FAILED(blurEngine->SetSampling(s.composition,true))) return false;
        HWND above=nullptr;
        if(s.composition.frozen) {
            for(const auto& color:colorSurfaces)
                if(color.includeIcons&&EqualRect(&s.rect,&color.rect)&&DesktopPlacementCurrent(color.composition.hwnd,color.rect)) {
                    above=color.composition.hwnd; break;
                }
            if(!above) for(const auto& vignette:surfaces)
                if(EqualRect(&s.rect,&vignette.rect)&&DesktopPlacementCurrent(vignette.hwnd,vignette.rect)) {
                    above=vignette.hwnd; break;
                }
        }
        if(!PlaceDesktopPopup(window,s.rect,visible,above)) return false;
    }
    // Recheck the pair on every show/recovery, not just at construction. The
    // cache retains correct relative order without repeatedly restacking DWM.
    for(auto& s:surfaces) if(IsWindowVisible(s.hwnd)&&!PositionSurface(s,true)) return false;
    if(!colorSurfaces.empty()&&!PositionColorSurfaces()) ClearColor();
    return true;
}
bool CanFreezeBlur() {
    return params.blurRenderRate!=blur_snapshot::RenderRate::VSync&&params.blurEnabled&&!paused&&!capturingPreview&&
        blurTransition.Target()&&!blurTimerArmed&&!blurPreviewSettling&&!colorTimerArmed&&
        !wallpaperCaptureClient&&blurEngine&&IsWindow(desktop);
}
void FailBlur(bool acknowledgeApply=true);
void ReportStillBlurFailure() {
    if(!PositionBlurSurfaces()) {
        FailBlur(false);
        return;
    }
    Status(L"部分或全部屏幕无法定格桌面 · 已停用受影响屏幕的模糊",false);
}
unsigned __stdcall RunBlurSnapshot(void* context) {
    std::unique_ptr<std::shared_ptr<blur_snapshot::Snapshot>> request(
        static_cast<std::shared_ptr<blur_snapshot::Snapshot>*>(context));
    if(SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED))) {
        blur_snapshot::RunCapture(**request);
        request.reset();
        RoUninitialize();
    }
    return 0;
}
void StartBlurSnapshot() {
    if(blurSnapshotThread||!CanFreezeBlur()) return;
    const auto needsSnapshot=[](const BlurSurface& surface) {
        return !surface.occluded&&!surface.freezeAttempted&&surface.composition.brushAttached;
    };
    try {
        std::shared_ptr<blur_snapshot::Snapshot> snapshot;
        for(const auto& s:blurSurfaces) {
            if(!needsSnapshot(s)) continue;
            if(!snapshot) snapshot=std::make_shared<blur_snapshot::Snapshot>();
            snapshot->monitors.push_back({s.rect,s.composition.radius,{}});
        }
        if(!snapshot) return;
        snapshot->host=desktop;
        if(streamFallback||!blur_snapshot::IsFixedRate(params.blurRenderRate)||snapshot->EnableStreaming(params.blurRenderRate)) {
            auto* context=new std::shared_ptr<blur_snapshot::Snapshot>(snapshot);
            const auto thread=_beginthreadex(nullptr,0,RunBlurSnapshot,context,0,nullptr);
            if(thread) {
                for(auto& surface:blurSurfaces) if(needsSnapshot(surface)) surface.freezeAttempted=true;
                blurSnapshot=std::move(snapshot);
                blurSnapshotThread=reinterpret_cast<HANDLE>(thread);
                return;
            }
            delete context;
        }
    } catch(const std::bad_alloc&) {
        // Treat allocation failure the same as failure to start the worker.
    }
    for(auto& surface:blurSurfaces) if(needsSnapshot(surface)) {
        surface.freezeAttempted=true;
        surface.stillUnavailable=true;
    }
    ReportStillBlurFailure();
}
bool ThawBlur() {
    if(blurSnapshot) blurSnapshot->Cancel();
    blurStreamGraphics.Reset();
    bool needsReposition=false;
    for(auto& s:blurSurfaces) {
        s.freezeAttempted=false;
        needsReposition|=s.stillUnavailable;
        s.stillUnavailable=false;
        s.snapshotTexture.Reset();
        if(s.composition.frozen) {
            if(FAILED(blurEngine->SetFrozenBrush(s.composition,{}))) return false;
            needsReposition=true;
        }
    }
    return !needsReposition||PositionBlurSurfaces();
}
bool SetLiveBlurRadius(float radius) {
    if(!params.blurEnabled||!blurEngine||blurSurfaces.empty()) return false;
    float previous=blurSurfaces.front().composition.radius;
    if(previous==radius) return true;
    if(!ThawBlur()) return false;
    for(auto& s:blurSurfaces) if(FAILED(blurEngine->SetRadius(s.composition,radius))) {
        for(auto& rollback:blurSurfaces) blurEngine->SetRadius(rollback.composition,previous);
        return false;
    }
    return true;
}
void EndBlurRadiusPreview(bool restartSnapshot=true) {
    SetLiveBlurRadius(static_cast<float>(params.blurRadius));
    if(blurPreviewProcess) { CloseHandle(blurPreviewProcess); blurPreviewProcess=nullptr; }
    blurPreviewClient=0;
    if(restartSnapshot) StartBlurSnapshot();
}
void SettleBlurPreview() {
    blurPreviewSettling=controller&&SetTimer(controller,9,150,nullptr);
    if(!blurPreviewSettling) StartBlurSnapshot();
}
void FailBlur(bool acknowledgeApply) {
    ClearBlur();
    Status(L"桌面模糊不可用 · 已安全关闭模糊，暗角不受影响",acknowledgeApply);
}
void DegradeBlurStream() {
    if(blurSnapshot) blurSnapshot->Cancel();
    streamFallback=true;
    for(auto& surface:blurSurfaces) {
        surface.snapshotTexture.Reset();
        if(!surface.composition.frozen) surface.freezeAttempted=false;
    }
    blurStreamGraphics.Reset();
    Status(L"系统暂时无法按指定帧率捕获桌面 · 改用静止模糊",false);
}
void UpdateBlurStream() {
    auto& snapshot=*blurSnapshot;
    if(snapshot.cancelled.load()) return;
    if(snapshot.host!=desktop||!CanFreezeBlur()) {
        if(!ThawBlur()) FailBlur();
        return;
    }
    if(!blurStreamGraphics&&FAILED(blurEngine->SnapshotDevice(snapshot.drawingDevice.Get(),blurStreamGraphics))) {
        DegradeBlurStream();
        return;
    }
    bool displayed=false,changed=false;
    for(auto& surface:blurSurfaces) {
        if(surface.occluded) continue;
        for(const auto& frame:snapshot.monitors) {
            if(!frame.ready||!EqualRect(&frame.screen,&surface.rect)||frame.radius!=surface.composition.radius) continue;
            HRESULT hr;
            if(surface.snapshotTexture) {
                hr=blurEngine->UpdateSnapshot(surface.snapshotTexture.Get(),frame.bitmap.Get());
            } else {
                desktop_blur::ComPtr<desktop_blur::C::ICompositionBrush> brush;
                hr=blurEngine->SnapshotBrush(blurStreamGraphics.Get(),frame.bitmap.Get(),brush,&surface.snapshotTexture);
                if(SUCCEEDED(hr)) hr=blurEngine->SetFrozenBrush(surface.composition,std::move(brush));
                if(SUCCEEDED(hr)) { changed=true; surface.stillUnavailable=false; }
                else surface.snapshotTexture.Reset();
            }
            if(FAILED(hr)) {
                // Keep the next frame from updating a surface after a failed submission.
                DegradeBlurStream();
                return;
            }
            displayed=true;
            break;
        }
    }
    // A capture may cover only some monitors. Never leave the others on a
    // compositor-rate blur for the lifetime of a successful stream.
    for(auto& surface:blurSurfaces) if(!surface.occluded&&surface.freezeAttempted&&
        !surface.composition.frozen&&!surface.stillUnavailable) {
        surface.stillUnavailable=true;
        changed=true;
    }
    if(changed&&!PositionBlurSurfaces()) {
        FailBlur(false);
        return;
    }
    if(displayed) SetEvent(snapshot.consumed);
    else DegradeBlurStream();
}
void FinishBlurSnapshot() {
    CloseHandle(blurSnapshotThread);
    blurSnapshotThread=nullptr;
    auto snapshot=std::move(blurSnapshot);
    const bool current=!snapshot->cancelled.load()&&snapshot->host==desktop;
    if(snapshot->streaming) {
        if(current&&CanFreezeBlur()) {
            DegradeBlurStream();
        }
        StartBlurSnapshot();
        return;
    }
    if(current&&CanFreezeBlur()) {
        desktop_blur::ComPtr<desktop_blur::C::ICompositionGraphicsDevice> graphics;
        const bool haveGraphics=snapshot->drawingDevice&&
            SUCCEEDED(blurEngine->SnapshotDevice(snapshot->drawingDevice.Get(),graphics));
        bool changed=false,failed=false;
        for(auto& surface:blurSurfaces) {
            const auto frame=std::find_if(snapshot->monitors.begin(),snapshot->monitors.end(),[&](const auto& item) {
                return EqualRect(&item.screen,&surface.rect)&&item.radius==surface.composition.radius;
            });
            if(frame==snapshot->monitors.end()||surface.composition.frozen) continue;
            desktop_blur::ComPtr<desktop_blur::C::ICompositionBrush> brush;
            const bool attached=haveGraphics&&frame->ready&&frame->bitmap&&
                SUCCEEDED(blurEngine->SnapshotBrush(graphics.Get(),frame->bitmap.Get(),brush))&&
                SUCCEEDED(blurEngine->SetFrozenBrush(surface.composition,std::move(brush)));
            surface.stillUnavailable=!attached;
            failed|=!attached;
            changed=true;
        }
        if(failed) ReportStillBlurFailure();
        else if(changed&&!PositionBlurSurfaces()) FailBlur(false);
    } else if(current&&!CanFreezeBlur()) {
        // A short preview lease can overlap delivery. Wait for its end.
        for(auto& s:blurSurfaces) if(!s.composition.frozen) s.freezeAttempted=false;
    }
    StartBlurSnapshot();
}
void RestartBlurStreamAfterFade() {
    if(blur_snapshot::IsFixedRate(params.blurRenderRate)&&
        std::any_of(blurSurfaces.begin(),blurSurfaces.end(),[](const auto& surface) { return !!surface.snapshotTexture; })) {
        if(!ThawBlur()) FailBlur();
    }
}
void RefreshBlurPolicy(HWND hwnd) {
    if(!params.blurEnabled&&!params.saturationEnabled) return;
    bool allowed=desktop_blur::TransparencyAllowed();
    if(allowed==blurPolicyAllowed) return;
    blurPolicyAllowed=allowed;
    if(!allowed) {
        ClearBlur(); ClearColor();
        Status(L"Windows 已关闭透明效果或开启高对比度 · 模糊与降饱和度已安全停用，暗角保留");
    }
    else SetTimer(hwnd,2,250,nullptr);
}
void FinishBlurAnimation() {
    const bool visible=blurTransition.Target();
    blurTransition.Reset(visible);
    StopBlurAnimation();
    // Hide and detach sampling first at the off endpoint, then set the static
    // value. A fully occluded monitor remains detached at either endpoint.
    if(!visible&&!PositionBlurSurfaces()) { FailBlur(); return; }
    for(auto& s:blurSurfaces) if(FAILED(blurEngine->FinishOpacityAnimation(s.composition,visible?1.0f:0.0f))) {
        FailBlur(); return;
    }
    if(!visible) {
        if(!ThawBlur()) FailBlur();
    } else {
        // If fade-out was reversed, keep its last frame through the reversal,
        // then reconnect the stream once the new fade-in has settled.
        RestartBlurStreamAfterFade();
        if(PositionBlurSurfaces()) StartBlurSnapshot();
        else FailBlur();
    }
}
void SetBlurVisibility(bool visible) {
    visible=visible&&params.blurEnabled&&!paused;
    if(blurSurfaces.empty()||visible==blurTransition.Target()) return;
    if(!visible&&blurSnapshot) {
        blurSnapshot->Cancel();
        for(auto& s:blurSurfaces) if(!s.composition.frozen) s.freezeAttempted=false;
    }
    const double now=ClockMs();
    if(!blurTransition.Retarget(visible,now,params.animationDurationMs)) return;
    if(params.animationDurationMs==0) { FinishBlurAnimation(); return; }
    const double duration=blurTransition.Remaining(now);
    if(!blurAnimationTick) blurAnimationTick=CreateWaitableTimerW(nullptr,FALSE,nullptr);
    if(!blurAnimationTick) { FinishBlurAnimation(); return; }
    blurTimerArmed=true;

    // A hidden surface is already transparent. Attach before submitting the
    // fade so cold starts use the same path as subsequent reversals.
    if(!PositionBlurSurfaces()) { FailBlur(); return; }
    desktop_blur::ComPtr<desktop_blur::C::ICompositionAnimation> animation;
    if(FAILED(blurEngine->CreateOpacityAnimation(duration,visible?1.0f:0.0f,animation))) {
        FinishBlurAnimation(); return;
    }
    for(auto& s:blurSurfaces) if(FAILED(blurEngine->StartOpacityAnimation(s.composition,animation.Get()))) {
        FinishBlurAnimation(); return;
    }
    // Windows samples the curve on compositor frames. The renderer wakes
    // once to detach the blur graph after the final frame has been presented.
    LARGE_INTEGER due{};
    due.QuadPart=-static_cast<LONGLONG>(std::ceil((duration+frameIntervalMs)*10000));
    if(!SetWaitableTimer(blurAnimationTick,&due,0,nullptr,nullptr,FALSE)) FinishBlurAnimation();
}
bool WantsDesktopBlur(bool enabled,bool isPaused,bool hasWindows,ForegroundKind kind,bool previousTarget=false) {
    return enabled&&!isPaused&&hasWindows&&
        (kind==ForegroundKind::Application||(kind==ForegroundKind::Transient&&previousTarget));
}
bool PositionColorSurfaces() {
    for(auto& s:colorSurfaces) {
        RECT safe=blur_bounds::DesktopArea(s.rect);
        if(!s.clipped||!EqualRect(&s.safe,&safe)) {
            if(!blurEngine||FAILED(blurEngine->Clip(s.composition,s.rect,safe))) return false;
            HRGN region=CreateRectRgn(safe.left-s.rect.left,safe.top-s.rect.top,safe.right-s.rect.left,safe.bottom-s.rect.top);
            if(!region) return false;
            if(!SetWindowRgn(s.composition.hwnd,region,FALSE)) { DeleteObject(region); return false; }
            s.safe=safe; s.clipped=true;
        }
        desktop_blur::ComPtr<desktop_blur::C::ICompositionBrush> texture;
        bool coveredByStill=false;
        if(blurTransition.Target()&&!blurTimerArmed&&!capturingPreview&&!wallpaperCaptureClient) {
            for(const auto& blur:blurSurfaces) if(blur.composition.frozenAttached&&
                EqualRect(&s.rect,&blur.rect)&&IsWindowVisible(blur.composition.hwnd)) {
                if(s.includeIcons) texture=blur.composition.frozen;
                else coveredByStill=!blur.snapshotTexture;
                break;
            }
        }
        if(!blurEngine||FAILED(blurEngine->SetColorInput(s.composition,std::move(texture)))) return false;
        bool visible=render_budget::ShouldSample(s.composition.radius<1&&!coveredByStill,
            !paused&&!capturingPreview&&!wallpaperCaptureClient&&(colorTransition.Target()||colorTimerArmed),s.occluded);
        if(!visible) {
            if(IsWindowVisible(s.composition.hwnd)) ShowWindow(s.composition.hwnd,SW_HIDE);
            if(!blurEngine||FAILED(blurEngine->SetSampling(s.composition,false))) return false;
            continue;
        }
        if(!blurEngine||FAILED(blurEngine->SetSampling(s.composition,true))) return false;
        if(s.includeIcons) {
            if(visible&&(!IsWindow(s.layer.wallpaper)||!IsWindow(s.layer.host))) return false;
            HWND above=nullptr;
            for(const auto& vignette:surfaces)
                if(EqualRect(&s.rect,&vignette.rect)&&DesktopPlacementCurrent(vignette.hwnd,vignette.rect)) { above=vignette.hwnd;break; }
            HWND frozenBelow=nullptr;
            for(const auto& blur:blurSurfaces)
                if(EqualRect(&s.rect,&blur.rect)&&DesktopPlacementCurrent(blur.composition.hwnd,blur.rect)) {
                    if(blur.composition.frozen) frozenBelow=blur.composition.hwnd;
                    else if(!above) above=blur.composition.hwnd;
                    break;
                }
            if(!PlaceDesktopPopup(s.composition.hwnd,s.rect,visible,above)) return false;
            if(frozenBelow&&!PlaceDesktopPopup(frozenBelow,s.rect,true,s.composition.hwnd)) return false;
        } else if(s.layer.background) {
            if(!wallpaper_layer::PlaceBackground(s.composition.hwnd,s.layer,s.rect,visible)) return false;
        } else if(!wallpaper_layer::Place(s.composition.hwnd,s.layer,s.rect,visible)) return false;
    }
    return true;
}
void AdvanceColorAnimation() {
    const bool visible=colorTransition.Target();
    colorTransition.Reset(visible); StopColorAnimation();
    for(auto& s:colorSurfaces) if(FAILED(blurEngine->FinishOpacityAnimation(s.composition,visible?1.f:0.f))) {
        ClearColor(); return;
    }
    if(!PositionColorSurfaces()) ClearColor();
}
void SetColorVisibility(bool visible) {
    const bool anchored=wallpaperProcess!=nullptr
        ||std::any_of(colorSurfaces.begin(),colorSurfaces.end(),
            [](const auto& s){return s.layer.background;});
    visible=visible&&params.saturationEnabled&&!paused&&anchored;
    if(colorSurfaces.empty()||visible==colorTransition.Target()) return;
    if(std::any_of(colorSurfaces.begin(),colorSurfaces.end(),[](const auto& s){return !s.includeIcons;})&&
        !ThawBlur()) FailBlur();
    double now=ClockMs(); if(!colorTransition.Retarget(visible,now,params.animationDurationMs)) return;
    if(!colorTimerArmed) {
        colorAnimationTick=CreateWaitableTimerExW(nullptr,nullptr,0x00000002,TIMER_ALL_ACCESS);
        if(!colorAnimationTick) colorAnimationTick=CreateWaitableTimerW(nullptr,FALSE,nullptr);
        colorTimerArmed=colorAnimationTick!=nullptr;
        if(!colorTimerArmed) { AdvanceColorAnimation(); return; }
    }
    if(!PositionColorSurfaces()) { ClearColor(); return; }
    const double duration=colorTransition.Remaining(now);
    desktop_blur::ComPtr<desktop_blur::C::ICompositionAnimation> animation;
    if(duration<=0||FAILED(blurEngine->CreateOpacityAnimation(duration,visible?1.f:0.f,animation))) {
        AdvanceColorAnimation();return;
    }
    for(auto& s:colorSurfaces) if(FAILED(blurEngine->StartOpacityAnimation(s.composition,animation.Get()))) {
        AdvanceColorAnimation();return;
    }
    LARGE_INTEGER due{};due.QuadPart=-static_cast<LONGLONG>(std::ceil((duration+frameIntervalMs)*10000));
    if(!SetWaitableTimer(colorAnimationTick,&due,0,nullptr,nullptr,FALSE)) AdvanceColorAnimation();
}
bool SetLiveSaturation(float percentage) {
    if(!params.saturationEnabled||!blurEngine||colorSurfaces.empty()) return false;
    float value=std::isfinite(percentage)?std::clamp(percentage,0.f,100.f)/100:1.f;
    float previous=colorSurfaces.front().composition.radius;
    if(previous!=value&&std::any_of(colorSurfaces.begin(),colorSurfaces.end(),[](const auto& s){return !s.includeIcons;})&&
        !ThawBlur()) FailBlur();
    for(auto& s:colorSurfaces) if(FAILED(blurEngine->SetRadius(s.composition,value))) {
        for(auto& rollback:colorSurfaces) blurEngine->SetRadius(rollback.composition,previous);
        return false;
    }
    return PositionColorSurfaces();
}
void EndSaturationPreview(bool restartSnapshot=true) {
    SetLiveSaturation(static_cast<float>(params.saturation));
    if(colorPreviewProcess) { CloseHandle(colorPreviewProcess); colorPreviewProcess=nullptr; }
    colorPreviewClient=0;
    if(restartSnapshot) StartBlurSnapshot();
}
std::vector<ColorSurface> PlanColorSurfaces(const std::vector<Surface>& monitors,const std::vector<wallpaper_layer::Layer>& layers) {
    std::vector<ColorSurface> desired;
    for(const auto& monitor:monitors) for(const auto& layer:layers) {
        RECT rect{};
        if(!IntersectRect(&rect,&layer.bounds,&monitor.rect)) continue;
        ColorSurface s;s.layer=layer;
        // 背景宿主采样的区域在图标视图之下，永远不包含图标；只有 darkenIcons
        // 且锚定 WE 壁纸分支时才使用覆盖整个桌面的 popup。
        s.includeIcons=params.darkenIcons&&!layer.background;
        s.rect=s.includeIcons?monitor.rect:rect;desired.push_back(std::move(s));
        if(params.darkenIcons&&!layer.background) break; // One full-desktop filter per monitor, never double-desaturate.
    }
    return desired;
}
HRESULT CreateColorSurface(ColorSurface& s) {
    DWORD extended=WS_EX_NOREDIRECTIONBITMAP|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE;
    DWORD style=WS_CHILD|WS_CLIPSIBLINGS;
    POINT origin{s.rect.left,s.rect.top};HWND host=s.layer.host;
    if(s.includeIcons) { extended|=WS_EX_LAYERED|WS_EX_TOOLWINDOW;style=WS_POPUP;host=desktop; }
    else if(!ScreenToClient(host,&origin)) return HRESULT_FROM_WIN32(GetLastError());
    s.composition.hwnd=CreateWindowExW(extended,L"Nocturne.ColorSurface",L"Penumbra saturation",style,origin.x,origin.y,
        s.rect.right-s.rect.left,s.rect.bottom-s.rect.top,host,nullptr,instance,nullptr);
    if(!s.composition.hwnd) return HRESULT_FROM_WIN32(GetLastError());
    if(s.includeIcons&&!SetLayeredWindowAttributes(s.composition.hwnd,0,255,LWA_ALPHA)) return HRESULT_FROM_WIN32(GetLastError());
    if(!blurEngine) blurEngine=std::make_unique<desktop_blur::Engine>();
    HRESULT hr=blurEngine->Attach(s.composition.hwnd,s.rect.right-s.rect.left,s.rect.bottom-s.rect.top,
        static_cast<float>(params.saturation/100),s.composition,desktop_blur::Filter::Saturation);
    return FAILED(hr)?hr:blurEngine->SetSampling(s.composition,false);
}
bool RefreshColorLayers() {
    colorLastResult=S_OK;
    if(!params.saturationEnabled||paused) { ClearColor(); return true; }
    // 优先锚定 WE 壁纸分支；没有 WE 时回退到 Explorer 的纯壁纸 WorkerW 宿主。
    auto desired=PlanColorSurfaces(surfaces,wallpaper_layer::Find());
    if(desired.empty()) desired=PlanColorSurfaces(surfaces,wallpaper_layer::FindBackground());
    const bool background=!desired.empty()&&desired.front().layer.background;
    bool same=!desired.empty()&&desired.size()==colorSurfaces.size()
        &&(background?IsWindow(desired.front().layer.host)
                     :wallpaperProcess&&WaitForSingleObject(wallpaperProcess,0)==WAIT_TIMEOUT);
    if(same) for(size_t i=0;i<desired.size();i++) {
        auto& a=desired[i];auto& b=colorSurfaces[i];
        if(a.includeIcons!=b.includeIcons||a.layer.wallpaper!=b.layer.wallpaper||a.layer.host!=b.layer.host||a.layer.pid!=b.layer.pid||!EqualRect(&a.rect,&b.rect)||!IsWindow(b.composition.hwnd)) { same=false;break; }
    }
    if(same) {
        if(PositionColorSurfaces()) return true;
        ClearColor(); colorLastResult=E_FAIL; return false;
    }
    ClearColor();
    if(desired.empty()) return true; // Waiting for a supported WE desktop.
    if(!desktop_blur::TransparencyAllowed()) { colorLastResult=HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);return false; }
    if(background) {
        // 背景路径锚定 Explorer 宿主，无引擎进程句柄可等；宿主变化由刷新检查发现。
        if(wallpaperProcess) { CloseHandle(wallpaperProcess); wallpaperProcess=nullptr; }
    } else {
        wallpaperProcess=wallpaper_layer::OpenEngine(desired.front().layer.pid);
        if(!wallpaperProcess) return true;
    }
    if(!blurEngine) blurEngine=std::make_unique<desktop_blur::Engine>();
    for(auto& s:desired) {
        // Unchecked: wallpaper-only child, preserving original icon colors.
        // Checked: retained desktop popup including icons, below apps/taskbar.
        HRESULT hr=CreateColorSurface(s);
        if(FAILED(hr)) { s.composition.Reset();ClearColor();colorLastResult=hr;return false; }
        colorSurfaces.push_back(std::move(s));
    }
    if(!PositionColorSurfaces()) { ClearColor();colorLastResult=E_FAIL;return false; }
    return true;
}
std::vector<BlurSurface> PlanBlurSurfaces(const std::vector<Surface>& monitors) {
    std::vector<BlurSurface> desired;
    for(const auto& monitor:monitors) {
        // Blur includes wallpaper, icons and text in BOTH darkenIcons modes.
        // Saturation still requires WE; its icon coverage follows darkenIcons.
        BlurSurface surface;surface.rect=monitor.rect;desired.push_back(std::move(surface));
    }
    return desired;
}
HRESULT CreateBlurSurface(BlurSurface& surface) {
    RECT rect=surface.rect;
    surface.composition.hwnd=CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP|WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
        L"Nocturne.BlurSurface",L"Penumbra desktop blur",WS_POPUP,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,desktop,nullptr,instance,nullptr);
    if(surface.composition.hwnd&&!SetLayeredWindowAttributes(surface.composition.hwnd,0,255,LWA_ALPHA)) return HRESULT_FROM_WIN32(GetLastError());
    if(!surface.composition.hwnd) return HRESULT_FROM_WIN32(GetLastError());
    if(!blurEngine) blurEngine=std::make_unique<desktop_blur::Engine>();
    HRESULT hr=blurEngine->Attach(surface.composition.hwnd,rect.right-rect.left,rect.bottom-rect.top,
        static_cast<float>(params.blurRadius),surface.composition);
    if(SUCCEEDED(hr)) hr=blurEngine->SetSampling(surface.composition,false);
    if(SUCCEEDED(hr)&&!ProtectBlurTaskbar(surface)) hr=E_FAIL;
    return hr;
}
bool RefreshBlurLayers() {
    blurLastResult=S_OK;
    if(!params.blurEnabled||paused) {ClearBlur();return true;}
    auto desired=PlanBlurSurfaces(surfaces);
    bool same=desired.size()==blurSurfaces.size();
    if(same) for(size_t index=0;index<desired.size();index++) {
        const auto& wanted=desired[index];const auto& current=blurSurfaces[index];
        if(!EqualRect(&wanted.rect,&current.rect)||!IsWindow(current.composition.hwnd)) {same=false;break;}
    }
    if(same) {
        if(PositionBlurSurfaces()) return true;
        ClearBlur();blurLastResult=E_FAIL;return false;
    }
    ClearBlur();
    if(desired.empty()) return true;
    for(auto& surface:desired) {
        HRESULT hr=CreateBlurSurface(surface);
        if(FAILED(hr)) {surface.composition.Reset();ClearBlur();blurLastResult=hr;return false;}
        blurSurfaces.push_back(std::move(surface));
    }
    if(!PositionBlurSurfaces()) {ClearBlur();blurLastResult=E_FAIL;return false;}
    return true;
}
BOOL CALLBACK CollectMonitor(HMONITOR monitor,HDC,LPRECT,LPARAM data) {
    MONITORINFOEXW info{}; info.cbSize=sizeof(info);
    if(GetMonitorInfoW(monitor,&info) && (!params.primary || (info.dwFlags&MONITORINFOF_PRIMARY))) {
        reinterpret_cast<std::vector<RECT>*>(data)->push_back(info.rcMonitor);
        DEVMODEW mode{}; mode.dmSize=sizeof(mode);
        if(EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode)&&mode.dmDisplayFrequency>=24) {
            detectedRefreshHz=std::max(detectedRefreshHz,(double)std::min<DWORD>(240,mode.dmDisplayFrequency));
            frameIntervalMs=1000.0/detectedRefreshHz;
        }
    }
    return TRUE;
}
bool CreateSurface(Surface& s) {
    if(IsWindow(s.hwnd)) return true;
    s.hwnd=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
        L"Nocturne.Surface",L"Nocturne vignette",WS_POPUP,0,0,1,1,nullptr,nullptr,instance,nullptr);
    return s.hwnd!=nullptr;
}
void FillVignette(Bitmap& bitmap) {
    vignette_pixels::Fill(bitmap.pixels,bitmap.width,bitmap.height,params);
}
void ProtectIcons(Bitmap& bitmap,const RECT& rect) {
    if(params.darkenIcons || iconMask.width<1) return;
    // Scan the compact existing bit mask, not every screen pixel. No extra
    // full-size mask, per-frame allocations or shifted/scaled icon holes.
    for(size_t byte=0;byte<iconMask.bits.size();byte++) {
        unsigned value=iconMask.bits[byte];
        while(value) {
            unsigned bit=__builtin_ctz(value); value&=value-1;
            size_t index=byte*8+bit;
            int x=static_cast<int>(index%iconMask.width)+iconMask.rect.left-rect.left;
            int y=static_cast<int>(index/iconMask.width)+iconMask.rect.top-rect.top;
            if(x>=0&&y>=0&&x<bitmap.width&&y<bitmap.height) bitmap.pixels[(size_t)y*bitmap.width+x]=0;
        }
    }
}
bool Submit(Surface& s,Bitmap& bitmap,BYTE opacity) {
    POINT source{}, destination{s.rect.left,s.rect.top};
    SIZE size{bitmap.width,bitmap.height}; BLENDFUNCTION blend{AC_SRC_OVER,0,opacity,AC_SRC_ALPHA};
    bool ok=UpdateLayeredWindow(s.hwnd,nullptr,&destination,&size,bitmap.dc,&source,0,&blend,ULW_ALPHA)!=FALSE;
    if(ok) { s.uploaded=true; s.opacity=opacity; }
    return ok;
}
bool Render(Surface& s,BYTE opacity=255) {
    Bitmap bitmap;
    if(!CreateSurface(s)||!bitmap.Create(s.rect.right-s.rect.left,s.rect.bottom-s.rect.top)) return false;
    FillVignette(bitmap); ProtectIcons(bitmap,s.rect);
    return Submit(s,bitmap,opacity);
}
bool RenderAnimation(Surface& s,double visibility) {
    BYTE opacity=(BYTE)std::lround(255*focus_animation::Opacity(visibility));
    if(!s.uploaded||!IsWindow(s.hwnd)) return Render(s,opacity);
    if(s.opacity==opacity) return true;
    BLENDFUNCTION blend{AC_SRC_OVER,0,opacity,AC_SRC_ALPHA};
    // A null source DC preserves the existing bitmap; ULW_ALPHA updates its
    // compositor constant alpha only. Do NOT use SetLayeredWindowAttributes:
    // it prevents later UpdateLayeredWindow bitmap updates on this HWND.
    bool ok=UpdateLayeredWindow(s.hwnd,nullptr,nullptr,nullptr,nullptr,nullptr,0,&blend,ULW_ALPHA)!=FALSE;
    if(ok) s.opacity=opacity;
    return ok;
}
void FailTransition() {
    StopAnimation(); transition.Reset(false);
    for(auto& s:surfaces) DropSurface(s);
    Status(L"暗角动画提交失败 · 已安全隐藏，可从托盘重新挂接");
}
void AdvanceAnimation() {
    double now=ClockMs(), submittedAt=now;
    bool running=transition.Running(now), visible=transition.Target();
    if(!running) {
        transition.Reset(visible);
        for(auto& s:surfaces) {
            if(!visible) { if(s.hwnd) ShowWindow(s.hwnd,SW_HIDE); }
            else if(!RenderAnimation(s,1)||!PositionSurface(s,true)) { FailTransition(); return; }
        }
        StopAnimation();
        if((readyIconCapture||(iconsDirty&&visible))&&controller) SetTimer(controller,5,120,nullptr);
        lastSubmitMs=ClockMs()-submittedAt;
        TraceFrame(visible?1:0); FlushFrameTrace();
        return;
    }
    double value=transition.Value(now);
    for(auto& s:surfaces) {
        bool showing=IsWindowVisible(s.hwnd)!=FALSE;
        if(!RenderAnimation(s,value)||(!showing&&!PositionSurface(s,true))) { FailTransition(); return; }
    }
    lastSubmitMs=ClockMs()-submittedAt;
    TraceFrame(value);
    // One-shot high-resolution timer: fractional refresh periods do not drift
    // to 16/32ms steps, and there is no timer once a transition finishes.
    double after=ClockMs();
    do { nextFrameAt+=frameIntervalMs; } while(nextFrameAt<=after);
    LARGE_INTEGER due{};
    due.QuadPart=-(LONGLONG)std::max(1.0,10000*std::min(nextFrameAt-after,transition.Remaining(after)));
    if(!SetWaitableTimer(animationTick,&due,0,nullptr,nullptr,FALSE)) FailTransition();
}
void SetVisibility(bool visible,bool animate=true) {
    if(paused||params.opacity==0||waitingForInitialIconMask) visible=false;
    double now=ClockMs();
    if(!animate||params.opacity==0||params.animationDurationMs==0) {
        if(visible==transition.Target()&&!transition.Running(now)) return;
        transition.Reset(visible); AdvanceAnimation(); return;
    }
    if(visible==transition.Target()) return;
    // Finish cold resource preparation BEFORE starting the clock. Keep only
    // the OS-owned surface while hidden; CPU bitmap memory is already freed.
    if(visible) for(auto& s:surfaces) if(!s.uploaded&&!Render(s,0)) { FailTransition(); return; }
    now=ClockMs();
    if(!transition.Retarget(visible,now,params.animationDurationMs)) return;
    if(!animationTimerArmed) {
        // WM_TIMER is low priority and can be starved by Explorer/accessibility
        // traffic. A waitable timer is handled directly by the message loop.
        animationTick=CreateWaitableTimerExW(nullptr,nullptr,0x00000002,TIMER_ALL_ACCESS);
        if(!animationTick) animationTick=CreateWaitableTimerW(nullptr,FALSE,nullptr);
        animationTimerArmed=animationTick!=nullptr;
        if(!animationTimerArmed) { transition.Reset(visible); AdvanceAnimation(); return; }
    }
    nextFrameAt=now;
    AdvanceAnimation();
}
bool UpdateRenderBudget(ForegroundKind kind) {
    bool changed=false;
    // Missing event hooks, Task View, the taskbar and desktop focus are all
    // fail-open. A 10-second recovery poll is not fast enough for unculling.
    if(occlusionMovingWindow&&(!IsWindow(occlusionMovingWindow)||IsIconic(occlusionMovingWindow))) occlusionMovingWindow=nullptr;
    bool allowed=locationHook&&moveSizeHook&&minimizeHook&&cloakHook&&foregroundHook&&windowHook&&
        !occlusionMovingWindow&&!occlusionSettling&&kind==ForegroundKind::Application;
    std::vector<RECT> monitors;
    if(allowed&&(!blurSurfaces.empty()||!colorSurfaces.empty())) for(const auto& monitor:surfaces)
        monitors.push_back(monitor.rect);
    const auto occluded=render_budget::IsMonitorsOccluded(monitors,IsApplicationWindow,desktop);
    auto covered=[&](const RECT& rect)->bool {
        for(size_t i=0;i<monitors.size();++i)
            if(render_budget::Contains(monitors[i],rect)) return occluded[i];
        return false;
    };
    for(auto& s:blurSurfaces) { bool next=covered(s.rect);changed|=s.occluded!=next;s.occluded=next; }
    for(auto& s:colorSurfaces) { bool next=covered(s.rect);changed|=s.occluded!=next;s.occluded=next; }
    return changed;
}
void UpdateWindowState() {
    TraceWindowState("windows");
    if(paused) return;
    if(!params.focusOnly&&!params.blurEnabled&&!params.saturationEnabled) return;
    // 规则闸门：命中黑名单或未命中白名单时，所有效果回到隐藏目标。
    if(!RuleAllowsForeground()) {
        if(params.focusOnly) SetVisibility(false);
        SetBlurVisibility(false);
        SetColorVisibility(false);
        return;
    }
    const auto state=ReadWindowState(GetForegroundWindow());
    bool hasWindows=state.hasWindows;
    ForegroundKind kind=state.kind;
    bool budgetChanged=UpdateRenderBudget(kind);
    if(params.focusOnly) SetVisibility(hasWindows);
    SetBlurVisibility(WantsDesktopBlur(params.blurEnabled,paused,hasWindows,kind,blurTransition.Target()));
    SetColorVisibility(WantsDesktopBlur(params.saturationEnabled,paused,hasWindows,kind,colorTransition.Target()));
    if(budgetChanged) {
        if(blur_snapshot::IsFixedRate(params.blurRenderRate)&&!ThawBlur()) FailBlur();
        if(!PositionBlurSurfaces()) FailBlur();
        StartBlurSnapshot();
    }
}
void QueueOnce(UINT message,bool& pending) {
    if(!pending) pending=PostMessageW(controller,message,0,0)!=FALSE;
}
void ResumeVignetteAfterIconCapture() {
    if(!waitingForInitialIconMask) return;
    waitingForInitialIconMask=false;
    SetVisibility(params.opacity>0&&(!params.focusOnly||HasApplicationWindow())
        &&RuleAllowsForeground(),params.focusOnly);
}
void ApplyCapturedIcons() {
    if(!readyIconCapture||animationTimerArmed) return;
    auto capture=std::move(readyIconCapture);
    RECT current{};
    DWORD owner=0;
    if(paused||params.darkenIcons||iconList!=capture->window||
       !GetWindowThreadProcessId(iconList,&owner)||owner!=capture->owner||
       !ReadIconCaptureRect(iconList,current)||!EqualRect(&current,&capture->rect)) {
        ResumeVignetteAfterIconCapture();
        return;
    }
    iconMaskUnavailable=false;
    iconMaskWindow=capture->window;
    auto& fresh=capture->result;
    const bool changed=fresh.bits!=iconMask.bits||!EqualRect(&fresh.rect,&iconMask.rect);
    iconMask=std::move(fresh);
    PublishIconMask(iconMask);
    if(changed&&params.opacity>0) {
        const BYTE opacity=transition.Target()?255:0;
        for(auto& s:surfaces) if(!Render(s,opacity)) { FailTransition(); break; }
    }
    ResumeVignetteAfterIconCapture();
}
void FinishIconCapture() {
    CloseHandle(iconCaptureThread);
    iconCaptureThread=nullptr;
    auto capture=std::move(iconCapture);
    if(!capture->cancelled.load()) {
        const bool usable=capture->succeeded&&GetTickCount64()<=iconCaptureDeadline;
        if(usable) {
            readyIconCapture=std::move(capture);
            ApplyCapturedIcons();
        } else {
            iconMaskUnavailable=!iconMaskWindow;
            ResumeVignetteAfterIconCapture();
        }
    }
    iconCaptureDeadline=0;
    if(iconsDirty&&!paused&&!params.darkenIcons&&controller) SetTimer(controller,5,350,nullptr);
}
// 增量重载判定：结构类字段（哪些表面存在、以什么节奏采样）变化必须走完整
// Rebuild；其余全部是像素级参数，增量路径重画位图即可。
constexpr bool CanIncrementalReload(const Params& before,const Params& after) {
    if(before.focusOnly!=after.focusOnly) return false;
    if(before.darkenIcons!=after.darkenIcons) return false;
    if(before.blurEnabled!=after.blurEnabled) return false;
    if(before.saturationEnabled!=after.saturationEnabled) return false;
    if(before.blurRenderRate!=after.blurRenderRate) return false;
    return true;
}
bool IncrementalReload(const Params& before) {
    if(paused||!CanIncrementalReload(before,params)||surfaces.empty()) return false;
    const BYTE alpha=transition.Target()?255:0;
    for(auto& s:surfaces) if(!Render(s,alpha)) return false;
    if(before.blurRadius!=params.blurRadius) {
        if(!RefreshBlurLayers()) return false;
        StartBlurSnapshot();
    }
    if(before.saturation!=params.saturation) {
        if(!RefreshColorLayers()) return false;
    }
    TraceWindowState("reload-incremental");
    // Status 同时确认 applied 事件：设置界面等待此信号判定应用完成。
    Status(L"参数已增量应用 · 桌面表面未重建");
    return true;
}
bool Rebuild();   // 完整重建：见下方定义；增量失败时的唯一回退路径。
void ReloadAndApply() {
    const Params before=params;
    Load();
    if(!IncrementalReload(before)) Rebuild();
}
bool Rebuild() {
    CancelIconCapture();
    Clear(); transition.Reset(false);
    blurPolicyAllowed=desktop_blur::TransparencyAllowed();
    if(paused) { Status(L"桌面效果已暂停 · 可从托盘恢复"); return true; }
    if(!LocateDesktop()) { Status(L"未找到桌面宿主 · 已安全隐藏，将自动重试"); return false; }
    RECT iconRect{};
    const bool protectIcons=!params.darkenIcons&&params.opacity>0&&ReadIconCaptureRect(iconList,iconRect);
    if(!protectIcons||iconMaskWindow!=iconList||!EqualRect(&iconMask.rect,&iconRect)) {
        iconMask={};
        iconMaskWindow=nullptr;
        PublishIconMask(iconMask);
    }
    iconsDirty=protectIcons&&!StartIconCapture();
    waitingForInitialIconMask=protectIcons&&!iconMaskWindow&&!iconsDirty;
    iconMaskUnavailable=protectIcons&&!iconMaskWindow&&iconsDirty;
    frameIntervalMs=1000.0/60;
    detectedRefreshHz=0;
    std::vector<RECT> monitors; EnumDisplayMonitors(nullptr,nullptr,CollectMonitor,reinterpret_cast<LPARAM>(&monitors));
    if(monitors.empty()) { Status(L"没有可用显示器"); return false; }
    for(const RECT& r:monitors) {
        Surface s; s.rect=r;
        surfaces.push_back(std::move(s));
    }
    // Prewarm at apply/startup even when the desktop currently has focus. A
    // later fully-hidden -> app transition has exactly the same path as a reversal.
    if(params.opacity>0) for(auto& s:surfaces) if(!Render(s,0)) { FailTransition(); return false; }
    bool visible=!waitingForInitialIconMask&&params.opacity>0&&(!params.focusOnly||HasApplicationWindow())
        &&RuleAllowsForeground();
    TraceWindowState("rebuild");
    SetVisibility(visible,params.focusOnly);
    if(!transition.Target()&&visible) return false;
    std::wstring message=params.focusOnly?L"暗角已应用 · 存在应用窗口时启用":L"暗角已应用";
    if(!params.darkenIcons&&iconMaskUnavailable) message+=L" · 未能识别桌面图标，图标将一并压暗";
    if(params.blurEnabled) {
        if(!RefreshBlurLayers()) {
            wchar_t error[100]; swprintf(error,100,L" · 模糊不可用（0x%08lX），暗角保留",static_cast<unsigned long>(blurLastResult));
            message+=error;
        } else if(blurSurfaces.empty()) {
            message+=L" · 模糊待命（没有可用显示器）";
        } else {
            UpdateWindowState();
            wchar_t appliedRadius[96];
            swprintf(appliedRadius,96,L" · 模糊半径 %.0f px · 应用获焦时模糊，点击桌面恢复清晰",params.blurRadius);
            message+=appliedRadius;
        }
    }
    if(params.saturationEnabled) {
        if(!RefreshColorLayers()) message+=L" · 降饱和度不可用，其他效果保留";
        else if(params.saturationEnabled&&colorSurfaces.empty()) message+=L" · 未找到可采样的壁纸宿主，降饱和度暂不可用";
        else if(colorSurfaces.empty()) message+=L" · 降饱和度待命（等待 Wallpaper Engine 壁纸）";
        else { wchar_t text[96];swprintf(text,96,L" · 饱和度 %.0f%%（%ls）",params.saturation,params.darkenIcons?L"壁纸与图标":L"仅壁纸");message+=text; }
        UpdateWindowState();
    }
    Status(message.c_str()); return true;
}
void OpenSettings() {
    wchar_t exe[32768]{};
    if(GetModuleFileNameW(nullptr,exe,32768)==0) {
        MessageBoxW(nullptr,L"无法定位程序目录，请从开始菜单重新打开设置。",L"Penumbra",MB_OK|MB_ICONERROR);
        return;
    }
    std::wstring path=exe; path=path.substr(0,path.find_last_of(L"\\/")+1)+L"Penumbra.exe";
    if(reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
        MessageBoxW(nullptr,L"无法打开设置。请保持 Penumbra.exe 与原生程序位于同一文件夹。",L"Penumbra",MB_OK|MB_ICONERROR);
}
bool AddTray() {
    bool added=trayIcon.Update(instance,controller,TrayId,TrayMessage,true);
    if(added) {
        HANDLE ready=OpenEventW(EVENT_MODIFY_STATE,FALSE,L"Local\\Penumbra.TrayReady.v1");
        if(ready) { SetEvent(ready);CloseHandle(ready); }
    }
    return added;
}
void Menu() {
    HMENU menu=CreatePopupMenu(); AppendMenuW(menu,MF_STRING,SettingsId,L"打开设置");
    AppendMenuW(menu,MF_STRING,ReloadId,L"重新挂接桌面"); AppendMenuW(menu,MF_STRING,PauseId,paused?L"恢复桌面效果":L"暂停桌面效果");
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr); AppendMenuW(menu,MF_STRING,ExitId,L"退出并恢复桌面");
    POINT p; GetCursorPos(&p); SetForegroundWindow(controller);
    UINT command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,controller,nullptr); DestroyMenu(menu);
    if(command==SettingsId) OpenSettings();
    if(command==ReloadId) { ReloadAndApply(); }
    if(command==PauseId) { paused=!paused; Rebuild(); }
    if(command==ExitId) PostQuitMessage(0);
    PostMessageW(controller,WM_NULL,0,0);
}
LRESULT CALLBACK SurfaceProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_NCHITTEST) return HTTRANSPARENT;
    if(msg==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if(msg==WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd,msg,wp,lp);
}
void CALLBACK DesktopEvent(HWINEVENTHOOK hook,DWORD event,HWND hwnd,LONG object,LONG,DWORD,DWORD) {
    if(hook==locationHook) {
        // Child accessibility/layout traffic cannot trigger a desktop scan.
        if(object==OBJID_WINDOW&&hwnd&&GetAncestor(hwnd,GA_ROOT)==hwnd)
            QueueOnce(WindowStateMessage,windowStatePending);
        return;
    }
    if(hook==moveSizeHook) {
        occlusionMovingWindow=event==EVENT_SYSTEM_MOVESIZESTART?GetAncestor(hwnd,GA_ROOT):nullptr;
        QueueOnce(WindowStateMessage,windowStatePending);
        return;
    }
    if(hook==minimizeHook) {
        // MINIMIZEEND means restoration begins, NOT that minimizing finished.
        // Eagerly restore sampling for either shell animation, then reconsider
        // once after it settles. Never wait for a paired event that may be hours
        // away, and never add a continuous fullscreen/foreground poll.
        occlusionSettling=true;
        SetTimer(controller,8,450,nullptr);
        QueueOnce(WindowStateMessage,windowStatePending);
        return;
    }
    if((params.blurEnabled||params.saturationEnabled)&&object==OBJID_WINDOW&&hwnd&&
       (wallpaper_layer::IsWallpaper(hwnd)||
        std::any_of(colorSurfaces.begin(),colorSurfaces.end(),[&](const ColorSurface& s){return s.layer.wallpaper==hwnd||s.layer.host==hwnd;})))
        QueueOnce(ColorHostMessage,colorHostPending);
    if(object==OBJID_WINDOW&&hwnd&&blur_bounds::IsTaskbar(hwnd))
        QueueOnce(BlurBoundsMessage,blurBoundsPending);
    if(event==EVENT_SYSTEM_FOREGROUND) {
        QueueOnce(WindowStateMessage,windowStatePending);
        QueueOnce(ReorderMessage,reorderPending);
        return;
    }
    if(hwnd==iconList || hwnd==icons) { QueueOnce(IconMessage,iconPending); return; }
    // A fullscreen app can change opacity, styles or its window region without
    // moving. Re-evaluate only its top-level state, not child control chatter.
    if(event==EVENT_OBJECT_STATECHANGE&&object==OBJID_WINDOW&&hwnd&&
       GetAncestor(hwnd,GA_ROOT)==hwnd&&(params.blurEnabled||params.saturationEnabled)) {
        QueueOnce(WindowStateMessage,windowStatePending);
        return;
    }
    if(hook==windowHook||hook==cloakHook) {
        if(object==OBJID_WINDOW&&(!IsWindow(hwnd)||GetAncestor(hwnd,GA_ROOT)==hwnd))
            QueueOnce(WindowStateMessage,windowStatePending);
        return;
    }
    if(hook==minimizeHook) QueueOnce(WindowStateMessage,windowStatePending);
    // The icon hook spans several object events. Ignore unrelated applications
    // here so animation/accessibility events cannot keep repositioning us.
    if(hook==iconHook) return;
    if(event==EVENT_OBJECT_REORDER && (object!=OBJID_WINDOW || (hwnd && hwnd!=desktop && hwnd!=GetDesktopWindow()))) return;
    QueueOnce(ReorderMessage,reorderPending);
}
LRESULT CALLBACK ControllerProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(previewMessage && msg==previewMessage) {
        capturingPreview=wp!=0;
        if(capturingPreview) SetTimer(hwnd,4,3000,nullptr); else KillTimer(hwnd,4);
        for(auto& s:surfaces) PositionSurface(s,true);
        if(!PositionBlurSurfaces()) FailBlur(false);
        if(!capturingPreview) StartBlurSnapshot();
        return 1;
    }
    if(taskbarCreated && msg==taskbarCreated) { AddTray(); SetTimer(hwnd,2,1500,nullptr); return 0; }
    switch(msg) {
    case ColorHostMessage:
        colorHostPending=false;SetTimer(hwnd,6,100,nullptr);return 0;
    case ColorValueMessage: {
        DWORD client=static_cast<DWORD>(lp);
        if(wp==104) {
            if(!client||colorSurfaces.empty()) return 0;
            if(wallpaperCaptureClient&&wallpaperCaptureClient!=client) return 0;
            wallpaperCaptureClient=client;SetTimer(hwnd,7,3000,nullptr);
            if(!PositionColorSurfaces()) ClearColor();
            return 1;
        }
        if(wp==105) {
            if(client==wallpaperCaptureClient) {
                wallpaperCaptureClient=0;KillTimer(hwnd,7);
                if(!PositionColorSurfaces()) ClearColor();
                StartBlurSnapshot();
            }
            return 1;
        }
        if(wp==101) { if(client==colorPreviewClient) EndSaturationPreview();return 1; }
        if(wp==102) return colorSurfaces.empty()?0:static_cast<LRESULT>(std::lround(colorSurfaces.front().composition.radius*100)+1);
        if(wp==103) return (wallpaperProcess?8:0)|(colorTransition.Target()?1:0)|(colorTimerArmed?2:0)|
            (!colorSurfaces.empty()&&IsWindowVisible(colorSurfaces.front().composition.hwnd)?4:0);
        if(wp>100||!client||colorSurfaces.empty()) return 0;
        if(colorPreviewClient!=client) {
            HANDLE process=OpenProcess(SYNCHRONIZE,FALSE,client);if(!process) return 0;
            EndSaturationPreview(false);colorPreviewProcess=process;colorPreviewClient=client;
        }
        if(!SetLiveSaturation(static_cast<float>(wp))) return 0;
        SettleBlurPreview(); return static_cast<LRESULT>(wp+1);
    }
    case BlurBoundsMessage:
        blurBoundsPending=false;
        if(!PositionBlurSurfaces()) FailBlur();
        return 0;
    case BlurRadiusMessage: {
        DWORD client=static_cast<DWORD>(lp);
        if(wp==49) { if(client==blurPreviewClient) EndBlurRadiusPreview(); return 1; }
        if(wp==50) return blurSurfaces.empty()?0:static_cast<LRESULT>(std::lround(blurSurfaces.front().composition.radius)+1);
        if(wp>48||!client||blurSurfaces.empty()) return 0;
        if(blurPreviewClient!=client) {
            HANDLE process=OpenProcess(SYNCHRONIZE,FALSE,client);
            if(!process) return 0;
            EndBlurRadiusPreview(false); blurPreviewProcess=process; blurPreviewClient=client;
        }
        if(!SetLiveBlurRadius(static_cast<float>(wp))) return 0;
        SettleBlurPreview(); return static_cast<LRESULT>(wp+1);
    }
    case ReorderMessage: reorderPending=false; SetTimer(hwnd,3,60,nullptr); return 0;
    case WindowStateMessage: windowStatePending=false; UpdateWindowState(); return 0;
    case IconMessage:
        iconPending=false;
        if(params.darkenIcons) return 0;
        iconsDirty=true;
        if(!paused&&(transition.Target()||animationTimerArmed)) SetTimer(hwnd,5,350,nullptr);
        return 0;
    case TrayMessage:
        if(LOWORD(lp)==NIN_SELECT || LOWORD(lp)==WM_LBUTTONDBLCLK) OpenSettings();
        else if(LOWORD(lp)==WM_CONTEXTMENU || LOWORD(lp)==WM_RBUTTONUP) Menu();
        return 0;
    case WM_DISPLAYCHANGE: SetTimer(hwnd,2,700,nullptr); return 0;
    case WM_SETTINGCHANGE:
        trayIcon.Update(instance,controller,TrayId,TrayMessage);
        // Theme, animation preference and unrelated app broadcasts do not
        // change our mask. Rebuilding for all of them cancelled live fades.
        if(wp==SPI_SETWORKAREA||wp==SPI_SETICONMETRICS) SetTimer(hwnd,2,700,nullptr);
        if(wp==SPI_SETDESKWALLPAPER&&params.blurRenderRate!=blur_snapshot::RenderRate::VSync) {
            if(!ThawBlur()) FailBlur();
            StartBlurSnapshot();
        }
        if((params.blurEnabled||params.saturationEnabled)&&(wp==SPI_SETHIGHCONTRAST||(lp&&wcscmp(reinterpret_cast<const wchar_t*>(lp),L"ImmersiveColorSet")==0))) {
            RefreshBlurPolicy(hwnd);
        }
        return 0;
    case WM_DWMCOMPOSITIONCHANGED:
        // Keep a valid surface until recovery actually runs. Do not introduce
        // a guaranteed clear frame before a delayed rebuild.
        if(params.blurEnabled||params.saturationEnabled) SetTimer(hwnd,2,250,nullptr);
        return 0;
    case WM_THEMECHANGED:
        trayIcon.Update(instance,controller,TrayId,TrayMessage);
        RefreshBlurPolicy(hwnd);
        return 0;
    case WM_DPICHANGED:
        trayIcon.Update(instance,controller,TrayId,TrayMessage);
        return 0;
    case WM_TIMER:
        if(wp==9) {
            KillTimer(hwnd,9); blurPreviewSettling=false; StartBlurSnapshot(); return 0;
        }
        if(wp==4) {
            KillTimer(hwnd,4); capturingPreview=false;
            for(auto& s:surfaces) PositionSurface(s,true);
            if(!PositionBlurSurfaces()) FailBlur(false);
            StartBlurSnapshot();
        }
        else if(wp==5) {
            KillTimer(hwnd,5);
            if(animationTimerArmed) { SetTimer(hwnd,5,120,nullptr); return 0; }
            ApplyCapturedIcons();
            if(iconsDirty&&!paused&&!params.darkenIcons&&params.opacity>0&&!iconCaptureThread) {
                iconsDirty=false;
                if(!StartIconCapture()&&!IsWindowVisible(iconList)) {
                    iconMask={};
                    iconMaskWindow=nullptr;
                    PublishIconMask(iconMask);
                    const BYTE opacity=transition.Target()?255:0;
                    for(auto& s:surfaces) if(!Render(s,opacity)) { FailTransition(); break; }
                }
            }
        }
        else if(wp==2) { KillTimer(hwnd,2); Rebuild(); }
        else if(wp==6) {
            KillTimer(hwnd,6);
            if(params.blurEnabled) RefreshBlurLayers();
            if(params.saturationEnabled) RefreshColorLayers();
            UpdateWindowState();
        }
        else if(wp==7) {
            KillTimer(hwnd,7);wallpaperCaptureClient=0;
            if(!PositionColorSurfaces()) ClearColor();
            StartBlurSnapshot();
        }
        else if(wp==8) {
            KillTimer(hwnd,8);occlusionSettling=false;UpdateWindowState();
        }
        else if(wp==1 && !paused) {
            HWND previous=desktop;
            bool intact=LocateDesktop() && previous==desktop && !surfaces.empty();
            // Hidden surfaces are cached too. Retry a failed/destroyed surface
            // even when FailTransition reset the visibility target to false.
            if(intact&&params.opacity>0) for(auto& s:surfaces) if(!IsWindow(s.hwnd)) { intact=false; break; }
            if(intact) for(auto& s:blurSurfaces) if(!IsWindow(s.composition.hwnd)) { intact=false; break; }
            if(!intact) Rebuild();
            else {
                if(params.blurEnabled) RefreshBlurLayers();
                UpdateWindowState();
                for(auto& s:surfaces) PositionSurface(s,true);
                PositionBlurSurfaces();
                if(params.saturationEnabled) { RefreshColorLayers();UpdateWindowState(); }
            }
        }
        else if(wp==3) {
            KillTimer(hwnd,3);
            for(auto& s:surfaces) PositionSurface(s, true);
            if(!PositionBlurSurfaces()) FailBlur(false);
        }
        return 0;
    case WM_HOTKEY:
        // 与托盘暂停同一语义：复用 Rebuild 的暂停/恢复路径，不新增状态。
        if(wp==1) { paused=!paused; Rebuild(); }
        return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION: if(wp) PostQuitMessage(0); return 0;
    case WM_CLOSE: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
int SelfTest() {
    Params p;
    if(Alpha(p,.5,.5)!=0 || std::abs(Alpha(p,0,0)-p.opacity)>1e-10) return 1;
    double previous=0;
    for(int i=0;i<=100;i++) { double a=Alpha(p,.5+i*.005,.5); if(!std::isfinite(a)||a<previous-1e-12||a>p.opacity) return 2; previous=a; }
    p.opacity=0; if(Alpha(p,0,0)!=0) return 3;
    p.opacity=1; p.feather=.05; p.shape=.3; if(Alpha(p,0,0)!=1) return 4;
    p.cx=.2; p.cy=.8; if(Alpha(p,.2,.8)!=0) return 5;
    using namespace focus_animation;
    if(Opacity(1)!=1||Opacity(0)!=0) return 6;
    if(Opacity(.75)!=.75||Opacity(.25)!=.25) return 7;
    Transition animation; animation.Reset(false); animation.Retarget(true,1000);
    double endpoint=1000+Transition::DurationMs;
    if(animation.Value(1000)!=0||!animation.Running(1100)||animation.Running(endpoint)||animation.Value(endpoint)!=1||animation.Velocity(endpoint)!=0) return 8;
    if(!(animation.Value(1050)>.36&&animation.Value(1050)<.39&&animation.Value(1100)>.60&&animation.Value(1100)<.64&&animation.Value(1360)>.97)) return 9;
    double partial=animation.Value(1120); animation.Retarget(false,1120);
    if(animation.Value(1120)!=partial||animation.Target()||animation.Value(2000)!=0) return 10;
    previous=0;
    for(int i=0;i<=100;i++) {
        double value=i/100.0, opacity=Opacity(value);
        if(opacity<previous||opacity<0||opacity>1) return 11;
        previous=opacity;
    }
    double lastValue=0,lastSpeed=EaseOut(0).slope;
    for(int i=1;i<=1000;i++) {
        auto sample=EaseOut(i/1000.0);
        if(sample.value<lastValue||sample.value>1||sample.slope<0||sample.slope>lastSpeed+1e-10) return 12;
        lastValue=sample.value;lastSpeed=sample.slope;
    }
    if(Transition::FullDurationMs(Speed::Fast)!=520||Transition::FullDurationMs(Speed::Balanced)!=800||
       Transition::FullDurationMs(Speed::Elegant)!=1200||p.animationDurationMs!=800) return 13;
    for(auto speed : {Speed::Fast,Speed::Balanced,Speed::Elegant}) {
        Transition fade;
        const double duration=Transition::FullDurationMs(speed);
        fade.Retarget(true,0,duration);
        if(fade.Value(0)!=0||fade.Value(duration)!=1||!fade.Running(duration-1)||fade.Running(duration)) return 14;
        double last=0;
        for(int i=1;i<=100;i++) {
            const double value=fade.Value(duration*i/100);
            if(value<last||value>1||std::abs(value-EaseOut(i/100.0).value)>1e-9) return 17;
            last=value;
        }
        const double reversalTime=duration*.4;
        const double beforeReversal=fade.Value(reversalTime);
        fade.Retarget(false,reversalTime,duration);
        if(fade.Value(reversalTime)!=beforeReversal||fade.Value(reversalTime+duration/10)>=beforeReversal||
           fade.Value(reversalTime+duration)!=0||fade.Running(reversalTime+duration)) return 18;
    }
    Transition custom;
    constexpr double start=500,duration=1770;
    if(!custom.Retarget(true,start,duration)||custom.Remaining(start)!=duration||
       std::abs(custom.Value(start+duration*.25)-EaseOut(.25).value)>1e-9||
       custom.Running(start+duration)||custom.Value(start+duration)!=1) return 19;
    if(!custom.Retarget(false,start+duration,0)||custom.Running(start+duration)||
       custom.Value(start+duration)!=0) return 20;
    return 0;
}
bool DispatchWork(DWORD timeout=INFINITE) {
    HANDLE events[11]{stopEvent,reloadEvent};
    DWORD count=2,darkIndex=MAXDWORD,blurIndex=MAXDWORD,previewIndex=MAXDWORD,colorIndex=MAXDWORD,colorPreviewIndex=MAXDWORD,wallpaperIndex=MAXDWORD;
    if(animationTimerArmed) { darkIndex=count; events[count++]=animationTick; }
    if(blurTimerArmed) { blurIndex=count; events[count++]=blurAnimationTick; }
    if(blurPreviewProcess) { previewIndex=count; events[count++]=blurPreviewProcess; }
    if(colorTimerArmed) { colorIndex=count;events[count++]=colorAnimationTick; }
    if(colorPreviewProcess) { colorPreviewIndex=count;events[count++]=colorPreviewProcess; }
    if(wallpaperProcess) { wallpaperIndex=count;events[count++]=wallpaperProcess; }
    const DWORD iconIndex=iconCaptureThread?count:MAXDWORD;
    if(iconCaptureThread) events[count++]=iconCaptureThread;
    const DWORD snapshotIndex=blurSnapshotThread?count:MAXDWORD;
    if(blurSnapshotThread) events[count++]=blurSnapshotThread;
    const DWORD blurFrameIndex=blurSnapshot&&blurSnapshot->streaming?count:MAXDWORD;
    if(blurFrameIndex!=MAXDWORD) events[count++]=blurSnapshot->ready;
    if(iconCaptureDeadline) {
        const ULONGLONG now=GetTickCount64();
        const DWORD remaining=now<iconCaptureDeadline?static_cast<DWORD>(iconCaptureDeadline-now):0;
        timeout=std::min(timeout,remaining);
    }
    DWORD wait=MsgWaitForMultipleObjectsEx(count,events,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    if(wait==WAIT_OBJECT_0||wait==WAIT_FAILED) return false;
    if(wait==WAIT_OBJECT_0+1) { paused=false; ReloadAndApply(); }
    if(darkIndex!=MAXDWORD&&wait==WAIT_OBJECT_0+darkIndex) AdvanceAnimation();
    if(blurIndex!=MAXDWORD&&wait==WAIT_OBJECT_0+blurIndex) FinishBlurAnimation();
    if(previewIndex!=MAXDWORD&&wait==WAIT_OBJECT_0+previewIndex) EndBlurRadiusPreview();
    if(colorIndex!=MAXDWORD&&wait==WAIT_OBJECT_0+colorIndex) { AdvanceColorAnimation(); StartBlurSnapshot(); }
    if(colorPreviewIndex!=MAXDWORD&&wait==WAIT_OBJECT_0+colorPreviewIndex) EndSaturationPreview();
    if(wallpaperIndex!=MAXDWORD&&wait==WAIT_OBJECT_0+wallpaperIndex) ClearColor();
    if(iconIndex!=MAXDWORD&&wait==WAIT_OBJECT_0+iconIndex) FinishIconCapture();
    if(snapshotIndex!=MAXDWORD&&wait==WAIT_OBJECT_0+snapshotIndex) FinishBlurSnapshot();
    if(blurFrameIndex!=MAXDWORD&&wait==WAIT_OBJECT_0+blurFrameIndex) UpdateBlurStream();
    if(wait!=WAIT_TIMEOUT) {
        MSG msg; unsigned messages=0;
        while(messages++<32&&PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if(msg.message==WM_QUIT) return false;
            TranslateMessage(&msg); DispatchMessageW(&msg);
        }
    }
    if(iconCaptureDeadline&&GetTickCount64()>=iconCaptureDeadline) {
        iconCapture->cancelled.store(true);
        iconCaptureDeadline=0;
        iconMaskUnavailable=!iconMaskWindow;
        ResumeVignetteAfterIconCapture();
    }
    return true;
}
int WINAPI wWinMain(HINSTANCE app,HINSTANCE,PWSTR args,int) {
    if(wcsstr(args,L"--self-test")) return SelfTest();
    const bool trayOnly=wcsstr(args,L"--tray-only")!=nullptr;
    instance=app; SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE mutex=CreateMutexW(nullptr,TRUE,L"Local\\Nocturne.Renderer.v1");
    if(!mutex) return 2;
    if(GetLastError()==ERROR_ALREADY_EXISTS) {
        if(trayOnly) {
            // Closing settings must never reload, unpause or replay effects.
            CloseHandle(mutex);return 0;
        }
        // Wait briefly for the first instance to publish its event handles.
        for(int i=0;i<30;i++) { HANDLE event=OpenEventW(EVENT_MODIFY_STATE,FALSE,L"Local\\Nocturne.Reload.v1");
            if(event) { SetEvent(event); CloseHandle(event); CloseHandle(mutex); return 0; } Sleep(50); }
        CloseHandle(mutex); return 3;
    }
    InitializePaths(); stopEvent=CreateEventW(nullptr,FALSE,FALSE,L"Local\\Nocturne.Stop.v1");
    reloadEvent=CreateEventW(nullptr,FALSE,FALSE,L"Local\\Nocturne.Reload.v1");
    appliedEvent=CreateEventW(nullptr,FALSE,FALSE,L"Local\\Nocturne.Applied.v1");
    if(!stopEvent||!reloadEvent||!appliedEvent) { CloseHandle(mutex); return 4; }
    WNDCLASSW wc{}; wc.hInstance=app; wc.hIcon=LoadIconW(app,MAKEINTRESOURCEW(branding::AppIcon)); wc.lpfnWndProc=SurfaceProc; wc.lpszClassName=L"Nocturne.Surface"; RegisterClassW(&wc);
    wc.lpszClassName=L"Nocturne.BlurSurface"; RegisterClassW(&wc);
    wc.lpszClassName=L"Nocturne.ColorSurface"; RegisterClassW(&wc);
    wc.lpfnWndProc=ControllerProc; wc.lpszClassName=L"Nocturne.Controller"; RegisterClassW(&wc);
    controller=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,wc.lpszClassName,L"Nocturne Controller",WS_POPUP,0,0,0,0,nullptr,nullptr,app,nullptr);
    if(!controller) { Status(L"无法创建后台控制窗口"); return 5; }
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    previewMessage=RegisterWindowMessageW(L"Nocturne.CapturePreview.v1");
    traceAnimation=wcsstr(args,L"--trace-animation")!=nullptr;
    if(traceAnimation) {
        FILE* file=_wfopen((configDir+L"\\animation-trace.csv").c_str(),L"w");
        if(file) { std::fputs("qpcMs,target,visibility,scale,opacity,windowVisible,submitMs\n",file); std::fclose(file); }
    }
    SetPriorityClass(GetCurrentProcess(),NORMAL_PRIORITY_CLASS);
    if(!AddTray()&&trayOnly) {
        DestroyWindow(controller);CloseHandle(stopEvent);CloseHandle(reloadEvent);CloseHandle(appliedEvent);CloseHandle(mutex);return 6;
    }
    paused=trayOnly;
    Load();
    foregroundHook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,DesktopEvent,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    minimizeHook=SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART,EVENT_SYSTEM_MINIMIZEEND,nullptr,DesktopEvent,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    windowHook=SetWinEventHook(EVENT_OBJECT_CREATE,EVENT_OBJECT_HIDE,nullptr,DesktopEvent,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    cloakHook=SetWinEventHook(EVENT_OBJECT_CLOAKED,EVENT_OBJECT_UNCLOAKED,nullptr,DesktopEvent,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    locationHook=SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE,EVENT_OBJECT_LOCATIONCHANGE,nullptr,DesktopEvent,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    moveSizeHook=SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART,EVENT_SYSTEM_MOVESIZEEND,nullptr,DesktopEvent,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    reorderHook=SetWinEventHook(EVENT_OBJECT_REORDER,EVENT_OBJECT_REORDER,nullptr,DesktopEvent,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    iconHook=SetWinEventHook(EVENT_OBJECT_CREATE,EVENT_OBJECT_NAMECHANGE,nullptr,DesktopEvent,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    if((!windowHook||!foregroundHook)&&(params.blurEnabled||params.saturationEnabled)) {
        params.blurEnabled=false;
        params.saturationEnabled=false;
        Rebuild();
        Status(L"窗口事件监听失败 · 已关闭自动模糊和降饱和度，暗角保留");
    } else if(!windowHook&&params.focusOnly) {
        Status(L"无法监听应用窗口 · 未启用暗角，请重新启动后台");
    } else { Rebuild(); UpdateWindowState(); }
    // Normal scheduling does not consume CPU while this thread is asleep. Idle
    // process priority starved focus notifications and animation under load.
    SetTimer(controller,1,10000,nullptr);
    while(DispatchWork()) { }
    if(foregroundHook) UnhookWinEvent(foregroundHook);
    if(minimizeHook) UnhookWinEvent(minimizeHook);
    if(windowHook) UnhookWinEvent(windowHook);
    if(cloakHook) UnhookWinEvent(cloakHook);
    if(locationHook) UnhookWinEvent(locationHook);
    if(moveSizeHook) UnhookWinEvent(moveSizeHook);
    if(reorderHook) UnhookWinEvent(reorderHook);
    if(iconHook) UnhookWinEvent(iconHook);
    CancelIconCapture();
    // A stalled Explorer may still be painting. Quit without joining the worker.
    if(iconCaptureThread) CloseHandle(iconCaptureThread);
    Clear(); ReleaseIconMaskShare(); blurEngine.reset(); trayIcon.Reset();
    UnregisterHotKey(controller,1);
    if(blurSnapshotThread) CloseHandle(blurSnapshotThread);
    DestroyWindow(controller); CloseHandle(stopEvent); CloseHandle(reloadEvent); CloseHandle(appliedEvent); CloseHandle(mutex); return 0;
}
