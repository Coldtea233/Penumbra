// 按应用规则的纯逻辑测试；ini 集成见 SaturationStateTests。
#include "../src/Nocturne.Renderer/app_rules.h"
#include <cwchar>

int main() {
    using namespace app_rules;
    std::vector<std::wstring> apps;
    ParseList(L"code.exe; NOTEPAD ,,WeChat",apps);
    if(apps.size()!=3||apps[0]!=L"code"||apps[1]!=L"notepad"||apps[2]!=L"wechat") return 1;
    ParseList(L"",apps);
    if(!apps.empty()) return 2;
    ParseList(L";;",apps);
    if(!apps.empty()) return 3;
    if(!Allows(Off,apps,L"anything.exe")) return 4;
    ParseList(L"game",apps);
    if(!Allows(Blacklist,apps,L"Code.EXE")) return 5;
    if(Allows(Blacklist,apps,L"game")) return 6;
    if(!Allows(Blacklist,apps,L"")) return 7;               // 桌面无进程 → 放行
    if(!Allows(Whitelist,apps,L"Game.exe")) return 8;
    if(Allows(Whitelist,apps,L"code")) return 9;
    if(Allows(Whitelist,apps,L"")) return 10;               // 桌面无进程 → 白名单下隐藏
    std::vector<std::wstring> empty;
    if(!Allows(Blacklist,empty,L"game")) return 11;          // 空黑名单=全放行
    if(Allows(Whitelist,empty,L"game")) return 12;           // 空白名单=全隐藏
    if(Normalize(L"App.exe")!=L"app"||Normalize(L"APP")!=L"app") return 13;
    return 0;
}
