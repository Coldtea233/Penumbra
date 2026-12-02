// 热键配置解析的纯逻辑测试；注册路径见主程序。
#include "../src/Nocturne.Renderer/hotkey_parse.h"

int main() {
    using namespace hotkey_config;
    Hotkey key;
    if(!Parse(L"Ctrl+Alt+B",key)) return 1;
    if(key.modifiers!=0x3||key.key!='B') return 2;
    if(!Parse(L"ctrl + shift + f5",key)) return 3;
    if(key.modifiers!=0x6||key.key!=0x74) return 4;
    if(!Parse(L"win+home",key)) return 5;
    if(key.modifiers!=0x8||key.key!=0x24) return 6;
    if(!Parse(L"alt+9",key)) return 7;
    if(key.modifiers!=0x1||key.key!='9') return 8;
    if(Parse(L"B",key)) return 9;               // 缺修饰符
    if(Parse(L"Ctrl+",key)) return 10;          // 空键段
    if(Parse(L"Ctrl++B",key)) return 11;        // 修饰段为空
    if(Parse(L"Ctrl+Ctrl+B",key)) return 12;    // 重复修饰符
    if(Parse(L"Ctrl+F13",key)) return 13;       // 越界功能键
    if(Parse(L"Ctrl+@",key)) return 14;         // 非法单字符
    if(Parse(L"",key)) return 15;               // 空串=未配置，不是错误键
    return 0;
}
