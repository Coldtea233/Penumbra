#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <algorithm>

namespace wallpaper_layer {
inline bool IsHost(HWND window) {
    wchar_t name[64]{}; GetClassNameW(window,name,64);
    return wcscmp(name,L"Progman")==0||wcscmp(name,L"WorkerW")==0;
}
inline bool IsWallpaper(HWND window) {
    wchar_t name[64]{}; GetClassNameW(window,name,64);
    return wcsncmp(name,L"WPE",3)==0;
}
inline HANDLE OpenEngine(DWORD pid) {
    DWORD session=0,current=0;
    if(!ProcessIdToSessionId(pid,&session)||!ProcessIdToSessionId(GetCurrentProcessId(),&current)||session!=current) return nullptr;
    HANDLE process=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process) return nullptr;
    wchar_t path[32768]{}; DWORD count=32768;
    bool valid=QueryFullProcessImageNameW(process,0,path,&count)!=FALSE;
    const wchar_t* name=wcsrchr(path,L'\\'); name=name?name+1:path;
    valid=valid&&(_wcsicmp(name,L"wallpaper32.exe")==0||_wcsicmp(name,L"wallpaper64.exe")==0)&&WaitForSingleObject(process,0)==WAIT_TIMEOUT;
    if(!valid) { CloseHandle(process); return nullptr; }
    return process;
}
struct Layer { HWND wallpaper{},host{}; DWORD pid{}; RECT bounds{}; bool background=false; };
inline std::vector<Layer> Find() {
    std::vector<Layer> layers;
    EnumWindows([](HWND root,LPARAM data)->BOOL {
        if(!IsHost(root)||!IsWindowVisible(root)) return TRUE;
        EnumChildWindows(root,[](HWND window,LPARAM data)->BOOL {
            if(!IsWallpaper(window)||!IsWindowVisible(window)) return TRUE;
            HWND host=GetParent(window);
            // Never attach to an application/browser/unknown host or alter a
            // wallpaper window. Our disposable child belongs to Explorer.
            if(!IsHost(host)) return TRUE;
            // Require a separate wallpaper branch. Sampling an icon-hosting
            // HWND would also desaturate GDI icons on some Explorer versions.
            if(FindWindowExW(host,nullptr,L"SHELLDLL_DefView",nullptr)) return TRUE;
            RECT bounds{}; if(!GetWindowRect(window,&bounds)||bounds.right<=bounds.left||bounds.bottom<=bounds.top) return TRUE;
            DWORD pid=0; GetWindowThreadProcessId(window,&pid);
            HANDLE process=OpenEngine(pid); if(!process) return TRUE; CloseHandle(process);
            auto& result=*reinterpret_cast<std::vector<Layer>*>(data);
            if(std::none_of(result.begin(),result.end(),[&](const Layer& item){return item.host==host&&EqualRect(&item.bounds,&bounds);}))
                result.push_back({window,host,pid,bounds});
            return TRUE;
        },data);
        return TRUE;
    },reinterpret_cast<LPARAM>(&layers));
    return layers;
}
// 非 Wallpaper Engine 环境：壁纸由 Explorer 的纯壁纸 WorkerW 绘制（不含图标
// 视图 SHELLDLL_DefView）。把降饱和采样子窗口放进该宿主即可采样壁纸；图标视图
// 是 Progman/DefView 一侧的兄弟窗口，位于其上，颜色不受影响。找不到纯壁纸
// 宿主（如壁纸直接由 Progman 绘制的系统）时返回空，调用方必须保持“不支持”
// 的诚实报告而不是退化为覆盖图标的实现。
inline std::vector<Layer> FindBackground() {
    std::vector<Layer> layers;
    EnumWindows([](HWND root,LPARAM data)->BOOL {
        if(!IsHost(root)||!IsWindowVisible(root)) return TRUE;
        // 图标宿主绝不作为背景锚点：进去就会采样到 GDI 图标。
        if(FindWindowExW(root,nullptr,L"SHELLDLL_DefView",nullptr)) return TRUE;
        // 已有 WE 壁纸分支的宿主由 Find() 负责，这里跳过（WE 窗口类名以 WPE 为前缀）。
        bool weBranch=false;
        EnumChildWindows(root,[](HWND child,LPARAM data)->BOOL {
            wchar_t name[64]{}; GetClassNameW(child,name,64);
            if(wcsncmp(name,L"WPE",3)==0) { *reinterpret_cast<bool*>(data)=true; return FALSE; }
            return TRUE;
        },reinterpret_cast<LPARAM>(&weBranch));
        if(weBranch) return TRUE;
        RECT bounds{}; if(!GetWindowRect(root,&bounds)||bounds.right<=bounds.left||bounds.bottom<=bounds.top) return TRUE;
        DWORD pid=0; GetWindowThreadProcessId(root,&pid);
        // 宿主属主是 Explorer 而非 WE 引擎，不做进程名校验；宿主失效由
        // 刷新检查的 IsWindow 判定（同 Place 对 layer.host 的处理）。
        auto& result=*reinterpret_cast<std::vector<Layer>*>(data);
        if(std::none_of(result.begin(),result.end(),[&](const Layer& item){return item.host==root&&EqualRect(&item.bounds,&bounds);}))
            result.push_back({root,root,pid,bounds,true});
        return TRUE;
    },reinterpret_cast<LPARAM>(&layers));
    return layers;
}
// 背景采样子窗口的落位：正确状态=可见、矩形匹配、宿内最顶层子窗口。
// 与 Place 不同，宿内没有 WPE 兄弟可作基准，因此以“上方无外进程兄弟”为准。
inline bool PlaceBackground(HWND window,const Layer& layer,const RECT& screen,bool visible) {
    if(!visible) { if(IsWindowVisible(window)) ShowWindow(window,SW_HIDE); return true; }
    if(!IsWindow(window)||!IsWindow(layer.host)||GetParent(window)!=layer.host) {
        if(IsWindow(window)) ShowWindow(window,SW_HIDE);
        return false;
    }
    // Explorer 可能在壁纸/桌面重启后把图标视图挂回宿主；出现立即停用。
    if(FindWindowExW(layer.host,nullptr,L"SHELLDLL_DefView",nullptr)) {ShowWindow(window,SW_HIDE);return false;}
    POINT origin{screen.left,screen.top}; ScreenToClient(layer.host,&origin);
    RECT current{}; GetWindowRect(window,&current);
    bool inOrder=true;
    for(HWND above=GetWindow(window,GW_HWNDPREV);above;above=GetWindow(above,GW_HWNDPREV)) {
        DWORD pid=0;GetWindowThreadProcessId(above,&pid);
        if(pid!=GetCurrentProcessId()) { inOrder=false;break; }
    }
    if(IsWindowVisible(window)&&EqualRect(&current,&screen)&&inOrder) return true;
    return SetWindowPos(window,HWND_TOP,origin.x,origin.y,screen.right-screen.left,screen.bottom-screen.top,SWP_NOACTIVATE|SWP_SHOWWINDOW)!=FALSE;
}
inline bool Place(HWND window,const Layer& layer,const RECT& screen,bool visible) {    if(!visible) { if(IsWindowVisible(window)) ShowWindow(window,SW_HIDE); return true; }
    if(!IsWindow(window)||!IsWindow(layer.host)||!IsWindow(layer.wallpaper)||GetParent(window)!=layer.host) {
        if(IsWindow(window)) ShowWindow(window,SW_HIDE);
        return false;
    }
    // Explorer can reparent its icon view after a wallpaper/desktop restart.
    // Stop sampling this branch immediately if it is no longer wallpaper-only.
    if(FindWindowExW(layer.host,nullptr,L"SHELLDLL_DefView",nullptr)) {ShowWindow(window,SW_HIDE);return false;}
    POINT origin{screen.left,screen.top}; ScreenToClient(layer.host,&origin);
    HWND anchor=HWND_TOP;
    RECT current{}; GetWindowRect(window,&current);
    bool inOrder=true,reachesWallpaper=false;
    // Adjacent monitor filters may share a host. They need not each be the
    // topmost child; repeatedly swapping those siblings would invalidate the
    // live backdrop every recovery check.
    for(HWND above=GetWindow(window,GW_HWNDPREV);above;above=GetWindow(above,GW_HWNDPREV)) {
        DWORD pid=0;GetWindowThreadProcessId(above,&pid);
        if(pid!=GetCurrentProcessId()) { inOrder=false;break; }
    }
    for(HWND below=GetWindow(window,GW_HWNDNEXT);below;below=GetWindow(below,GW_HWNDNEXT)) {
        if(below==layer.wallpaper) { reachesWallpaper=true;break; }
    }
    if(IsWindowVisible(window)&&EqualRect(&current,&screen)&&inOrder&&reachesWallpaper) return true;
    return SetWindowPos(window,anchor,origin.x,origin.y,screen.right-screen.left,screen.bottom-screen.top,SWP_NOACTIVATE|SWP_SHOWWINDOW)!=FALSE;
}
}
