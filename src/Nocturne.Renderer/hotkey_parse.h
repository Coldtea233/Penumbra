#pragma once
#include <cwctype>
#include <string>

// 全局热键配置解析。语法："修饰+修饰+键"，如 "Ctrl+Alt+B"、"Ctrl+Shift+F5"。
// 修饰至少一个（Ctrl/Alt/Shift/Win，大小写不敏感）；键名可以是单个字母或数字、
// F1..F12，或 Space/Tab/Home/End/PgUp/PgDn/Ins/Del。非法组合一律拒绝，
// 调用方必须响亮报告而不是静默忽略。
namespace hotkey_config {
struct Hotkey { unsigned modifiers = 0; unsigned key = 0; };

inline unsigned ModifierToken(const std::wstring& token, bool& ok) {
    std::wstring lower = token;
    for (auto& c : lower) c = static_cast<wchar_t>(towlower(c));
    ok = true;
    if (lower == L"ctrl") return 0x2;            // MOD_CONTROL
    if (lower == L"alt") return 0x1;             // MOD_ALT
    if (lower == L"shift") return 0x4;           // MOD_SHIFT
    if (lower == L"win") return 0x8;             // MOD_WIN
    ok = false;
    return 0;
}

inline unsigned KeyToken(const std::wstring& token, bool& ok) {
    ok = true;
    std::wstring lower = token;
    for (auto& c : lower) c = static_cast<wchar_t>(towlower(c));
    struct Named { const wchar_t* name; unsigned key; };
    constexpr Named named[] = {
        {L"space", 0x20}, {L"tab", 0x09}, {L"home", 0x24}, {L"end", 0x23},
        {L"pgup", 0x21}, {L"pgdn", 0x22}, {L"ins", 0x2D}, {L"del", 0x2E},
    };
    for (const auto& item : named)
        if (lower == item.name) return item.key;
    if (lower.size() == 1) {
        const wchar_t c = lower[0];
        if (c >= L'a' && c <= L'z') return static_cast<unsigned>(L'A' + (c - L'a'));
        if (c >= L'0' && c <= L'9') return static_cast<unsigned>(c);
        ok = false;
        return 0;
    }
    if (lower.size() >= 2 && lower[0] == L'f') {
        unsigned number = 0;
        for (size_t i = 1; i < lower.size(); ++i) {
            if (lower[i] < L'0' || lower[i] > L'9') { ok = false; return 0; }
            number = number * 10 + static_cast<unsigned>(lower[i] - L'0');
        }
        if (number >= 1 && number <= 12) return 0x70 + number - 1;  // VK_F1..VK_F12
    }
    ok = false;
    return 0;
}

inline bool Parse(const wchar_t* text, Hotkey& out) {
    out = {};
    std::wstring raw = text ? text : L"";
    if (raw.empty()) return false;
    unsigned modifiers = 0;
    size_t begin = 0;
    bool ok = false;
    bool hasKey = false;
    while (true) {
        const size_t plus = raw.find(L'+', begin);
        std::wstring token = raw.substr(begin, plus == std::wstring::npos
            ? std::wstring::npos : plus - begin);
        // 去除段内空白：允许 "ctrl + alt + b" 的写法。
        std::wstring trimmed;
        for (const wchar_t c : token) if (!iswspace(c)) trimmed.push_back(c);
        if (trimmed.empty()) return false;
        if (plus == std::wstring::npos) {
            out.key = KeyToken(trimmed, ok);
            if (!ok || out.key == 0 || modifiers == 0) return false;
            hasKey = true;
            break;
        }
        const unsigned modifier = ModifierToken(trimmed, ok);
        if (!ok) return false;
        if (modifiers & modifier) return false;  // 重复修饰符
        modifiers |= modifier;
        begin = plus + 1;
    }
    if (!hasKey) return false;
    out.modifiers = modifiers;
    return true;
}
}
