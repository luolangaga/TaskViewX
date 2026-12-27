#pragma once
#include <string>
#include <vector>
struct MenuChoice {
    int id;
    std::wstring title;
    std::vector<MenuChoice> children{};
    bool checked = false, enabled = true;
};
int showFluent(HWND owner, POINT pt, bool light, const std::vector<MenuChoice> &choices,
               LPCWSTR prompt = nullptr, bool confirm = false, std::wstring *input = nullptr) noexcept;
