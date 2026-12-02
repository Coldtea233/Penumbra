#pragma once
#include <cwctype>
#include <string>
#include <vector>

// 按应用规则。语义（唯一入口是 UpdateWindowState 的规则闸门）：
//   Off      —— 规则不参与，行为与旧版完全一致；
//   Blacklist—— 前台进程命中名单 → 全部效果隐藏；桌面或未识别进程 → 效果照常；
//   Whitelist—— 前台进程命中名单 → 效果照常；其余（含桌面）→ 全部效果隐藏。
// 名单语法：分号或逗号分隔，忽略空段；大小写不敏感；可带 .exe 后缀；
// 空名单：黑名单视为全放行，白名单视为全隐藏（显式行为，不静默翻转为 Off）。
namespace app_rules {
enum Mode : int { Off = 0, Blacklist = 1, Whitelist = 2 };
constexpr int ModeCount = 3;

inline std::wstring Normalize(std::wstring text) {
    size_t begin = text.find_first_not_of(L" \t");
    size_t end = text.find_last_not_of(L" \t");
    text = begin == std::wstring::npos ? std::wstring() : text.substr(begin, end - begin + 1);
    if (text.size() > 4) {
        std::wstring tail = text.substr(text.size() - 4);
        for (auto& c : tail) c = static_cast<wchar_t>(towlower(c));
        if (tail == L".exe") text.resize(text.size() - 4);
    }
    for (auto& c : text) c = static_cast<wchar_t>(towlower(c));
    return text;
}

inline void ParseList(const wchar_t* text, std::vector<std::wstring>& out) {
    out.clear();
    std::wstring raw = text ? text : L"";
    size_t begin = 0;
    while (true) {
        const size_t comma = raw.find_first_of(L";,", begin);
        std::wstring item = Normalize(raw.substr(begin, comma == std::wstring::npos
            ? std::wstring::npos : comma - begin));
        if (!item.empty()) out.push_back(item);
        if (comma == std::wstring::npos) break;
        begin = comma + 1;
    }
}

inline bool Contains(const std::vector<std::wstring>& apps, const wchar_t* process) {
    const std::wstring name = Normalize(process);
    for (const auto& item : apps) if (item == name) return true;
    return false;
}

inline bool Allows(int mode, const std::vector<std::wstring>& apps, const wchar_t* process) {
    switch (mode) {
    case Blacklist: return !Contains(apps, process);
    case Whitelist: return Contains(apps, process);
    default: return true;
    }
}
}
