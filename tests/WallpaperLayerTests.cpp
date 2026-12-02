// 背景（非 Wallpaper Engine）锚点逻辑的纯窗口测试：伪造宿主与子窗口，
// 不触碰真实桌面壁纸、设置或前台。图标宿主与 WE 分支必须被拒绝。
#define UNICODE
#define _UNICODE
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <vector>
#include "../src/Nocturne.Renderer/wallpaper_layer.h"

static HWND MakeWindow(const wchar_t* cls,HWND parent,DWORD style,int x,int y) {
    return CreateWindowExW(0,cls,L"Penumbra wallpaper layer test",style,x,y,240,120,
        parent,nullptr,GetModuleHandleW(nullptr),nullptr);
}
int main() {
    WNDCLASSW wc{}; wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=DefWindowProcW;
    int failures=0;
    auto check=[&](bool condition,const char* message) {
        std::printf("%s: %s\n",condition?"PASS":"FAIL",message); if(!condition) ++failures;
    };
    for(const wchar_t* name:{L"WorkerW",L"Progman",L"WPE_Graph",L"SHELLDLL_DefView",L"Nocturne.ColorSurface"}) {
        wc.lpszClassName=name;
        if(!RegisterClassW(&wc)) return 2;
    }
    // 屏幕外伪造宿主，绝不遮挡真实桌面。
    HWND pureHost=MakeWindow(L"WorkerW",nullptr,WS_POPUP|WS_VISIBLE,-21000,-21000);
    HWND iconHost=MakeWindow(L"Progman",nullptr,WS_POPUP|WS_VISIBLE,-23000,-23000);
    HWND weHost=MakeWindow(L"WorkerW",nullptr,WS_POPUP|WS_VISIBLE,-25000,-25000);
    HWND defView=MakeWindow(L"SHELLDLL_DefView",iconHost,WS_CHILD|WS_VISIBLE,0,0);
    HWND weWallpaper=MakeWindow(L"WPE_Graph",weHost,WS_CHILD|WS_VISIBLE,0,0);
    if(!pureHost||!iconHost||!weHost||!defView||!weWallpaper) return 3;
    RECT hostRect{}; GetWindowRect(pureHost,&hostRect);
    wallpaper_layer::Layer backgroundLayer{pureHost,pureHost,GetCurrentProcessId(),hostRect,true};
    wallpaper_layer::Layer iconLayer{iconHost,iconHost,GetCurrentProcessId(),hostRect,false};
    auto found=wallpaper_layer::FindBackground();
    auto hasHost=[&](HWND host) {
        return std::any_of(found.begin(),found.end(),[&](const auto& l){return l.host==host;});
    };
    check(hasHost(pureHost),"pure wallpaper host is discoverable");
    check(!hasHost(iconHost),"icon host is never a background anchor");
    check(!hasHost(weHost),"WE branch host is left to the WE path");
    check(found.empty()||std::all_of(found.begin(),found.end(),
        [](const auto& l){return l.background;}),"background layers are flagged");
    HWND child=MakeWindow(L"Nocturne.ColorSurface",pureHost,WS_CHILD,0,0);
    if(!child) return 4;
    check(wallpaper_layer::PlaceBackground(child,backgroundLayer,hostRect,true),"background surface places inside host");
    check(IsWindowVisible(child),"background surface becomes visible");
    RECT placed{}; GetWindowRect(child,&placed);
    check(EqualRect(&placed,&hostRect),"background surface covers the host area");
    check(GetWindow(child,GW_HWNDPREV)==nullptr,"background surface sits on top of its host");
    check(wallpaper_layer::PlaceBackground(child,backgroundLayer,hostRect,true),"repeat placement stays idempotent");
    check(GetWindow(child,GW_HWNDPREV)==nullptr,"repeat placement never restacks");
    check(wallpaper_layer::PlaceBackground(child,backgroundLayer,hostRect,false),"hide request succeeds");
    check(!IsWindowVisible(child),"hide disconnects sampling without destroying the surface");
    check(wallpaper_layer::PlaceBackground(child,backgroundLayer,hostRect,true)&&IsWindowVisible(child),"reshow uses the same window");
    HWND iconChild=MakeWindow(L"Nocturne.ColorSurface",iconHost,WS_CHILD,0,0);
    if(!iconChild) return 5;
    check(!wallpaper_layer::PlaceBackground(iconChild,iconLayer,hostRect,true),"icon host placement is refused");
    check(!IsWindowVisible(iconChild),"refused placement stays hidden");
    // 宿主换窗：父窗口与层记录不一致必须拒绝，防止采样错误分支。
    wallpaper_layer::Layer staleLayer{pureHost,pureHost,GetCurrentProcessId(),hostRect,true};
    HWND orphan=MakeWindow(L"Nocturne.ColorSurface",iconHost,WS_CHILD,0,0);
    if(!orphan) return 6;
    check(!wallpaper_layer::PlaceBackground(orphan,staleLayer,hostRect,true)&&!IsWindowVisible(orphan),
        "reparented surface refuses the stale layer record");
    DestroyWindow(child); DestroyWindow(iconChild); DestroyWindow(orphan);
    DestroyWindow(defView); DestroyWindow(weWallpaper);
    DestroyWindow(pureHost); DestroyWindow(iconHost); DestroyWindow(weHost);
    std::printf("{\"WallpaperLayerChecks\":16,\"Failures\":%d,\"RealDesktopUntouched\":true}\n",failures);
    return failures?1:0;
}
