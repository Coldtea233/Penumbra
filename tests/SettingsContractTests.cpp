// 配置单一来源契约（C++ 侧）：C# Settings.Serialize() 的黄金夹具必须被
// Load() 逐字段解析为约定值。夹具由 ManagedChecks 校验/再生，两侧漂移即红。
#define wWinMain PenumbraApplicationMain
#include "../src/Nocturne.Renderer/main.cpp"
#undef wWinMain

#include <cstdio>

int main() {
    unsigned checks=0,failures=0;
    auto check=[&](bool good,const char* name){checks++;if(!good){failures++;std::printf("FAIL %s\n",name);}};
    // 夹具与沙盒一律按测试可执行文件自身路径解析（tests\bin\..），不依赖调用方工作目录。
    wchar_t exePath[32768],exeDir[32768];
    GetModuleFileNameW(nullptr,exePath,32768);
    wchar_t* slash=std::wcsrchr(exePath,L'\\');
    if(slash) *slash=L'\0';
    std::swprintf(exeDir,32768,L"%ls",exePath);
    wchar_t source[32768],resolved[32768],dest[32768],destName[32768];
    std::swprintf(source,32768,L"%ls\\..\\fixtures\\settings-contract.ini",exeDir);
    std::swprintf(destName,32768,L"%ls\\ContractSettings-%lu.ini",exeDir,GetCurrentProcessId());
    GetFullPathNameW(source,32768,resolved,nullptr);
    GetFullPathNameW(destName,32768,dest,nullptr);
    // 拷贝到测试沙盒再解析：Load 会写 capabilities.ini 等伴随文件，不得污染夹具目录。
    if(!CopyFileW(resolved,dest,FALSE)) { std::printf("FAIL fixture copy from %ls\n",resolved); return 1; }
    configFile=dest;
    Load();
    auto close=[&](double a,double b){return std::fabs(a-b)<1e-9;};
    check(close(params.opacity,.37)&&close(params.radius,.52)&&close(params.feather,.7)&&close(params.shape,1.4),
        "base geometry matches contract");
    check(close(params.cx,.42)&&close(params.cy,.58)&&params.tint==1&&params.primary,
        "tint preset and screen scope match");
    check(params.darkenIcons&&!params.focusOnly,"icon and focus modes match");
    check(params.blurEnabled&&close(params.blurRadius,18.5),"blur radius matches");
    check(params.saturationEnabled&&close(params.saturation,55),"saturation matches");
    check(params.curve==3&&params.customTint&&params.customR==26&&params.customG==43&&params.customB==60,
        "curve and tint color match");
    check(params.tier==2&&params.tierExplicit,"performance tier matches");
    check(params.ruleMode==2&&params.rules.size()==3&&params.rules[0]==L"code"
        &&params.rules[1]==L"notepad"&&params.rules[2]==L"wechat","app rules match");
    check(params.hotkeyPause==L"Ctrl+Alt+P","hotkey matches");
    check(params.blurRenderRate==blur_snapshot::RenderRate::Hz60,"blur rate matches");
    check(params.animationDurationMs==1140,"elegant duration matches");
    DeleteFileW(dest);
    std::printf("{\"SettingsContractChecks\":%u,\"Failures\":%u,\"FixtureUntouched\":true}\n",checks,failures);
    return failures?1:0;
}
