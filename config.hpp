#pragma once
#include <windows.h>
#include "minimize_pose.hpp"
#include <string>
#include <algorithm>
#include <shlobj.h>
using std::wstring;
inline wstring folder() {
    wchar_t p[MAX_PATH]{};
    SHGetFolderPath(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, p);
    wstring root = wstring(p) + L"\\TaskViewX";
    CreateDirectory(root.c_str(), nullptr);
    return root;
}
inline const wstring ini = folder() + L"\\profiles.ini";
inline int option(LPCWSTR section, LPCWSTR key, int def, int lo = 0, int hi = 1) {
    return std::clamp(int(GetPrivateProfileInt(section, key, def, ini.c_str())), lo, hi);
}
inline bool genieEnabled() {
    return useGenie(option(L"General", L"MinimizeMotion", 0) != 0,
                    GetPrivateProfileInt(L"General", L"MinimizeStyle", 0, ini.c_str()));
}
inline void save(LPCWSTR section, LPCWSTR key, int val) {
    WritePrivateProfileString(section, key, std::to_wstring(val).c_str(), ini.c_str());
}
inline wstring exe(LPCWSTR file) {
    wchar_t path[32768]{};
    GetModuleFileName(nullptr, path, 32768);
    wstring p(path);
    return p.substr(0, p.rfind(L'\\') + 1) + file;
}
inline constexpr auto engine = L"TaskViewX.Controller.1";
inline constexpr UINT controllerStatus = WM_APP + 123;
enum : UINT { ALT = WM_APP + 5, WIN, ACCEPT, CANCEL, NEXT, TRAY, CONFIG, STOP, DRAG, FRAME, SEARCH, REFRESH };
// Preserve pre-0.9 combinations until the first layout edit, including imported profiles.
inline int captionStyle(LPCWSTR s) {
    int legacy = option(s, L"Titles", 1) ? option(s, L"Cards", 1) : 3;
    return option(s, L"CaptionStyle", legacy, 0, 3);
}
inline int desktopStyle(LPCWSTR s) {
    int legacy = option(s, L"Bottom", 1) && option(s, L"Cards", 1);
    return option(s, L"DesktopStyle", legacy, 0, 3);
}
inline int captionBottom(LPCWSTR s) { return option(s, L"CaptionBottom", !option(s, L"Cards", 1)); }
inline void preserveLayout(LPCWSTR s) {
    save(s, L"CaptionStyle", captionStyle(s));
    save(s, L"CaptionBottom", captionBottom(s));
    save(s, L"DesktopStyle", desktopStyle(s));
}
struct Style {
    int caption = 1, desktop = 1, closeButton = 1;
    int below = 0;
    bool above() const { return titles && !below; }
    bool previews() const { return desktop == 1; }
    bool showBar() const { return desktop != 3; }
    int icons = 1;
    bool grouped = false;
    int cards, origin, material, layout, sort, titles, bar, opacity, accent;
    float gap, round, speed, damping, travel;
    void load(bool alt) {
        LPCWSTR s = alt ? L"Alt" : L"Win";
        icons = option(s, L"Icons", 1);
        grouped = option(s, L"SnapGroups", 1) != 0;
        cards = option(s, L"Cards", 1);
        origin = option(s, L"Origin", 1);
        material = option(s, L"Material", 4, 0, 7);
        layout = option(s, L"Layout", 0, 0, 4);
        sort = option(s, L"Order", 0, 0, 2);
        below = captionBottom(s);
        caption = captionStyle(s);
        desktop = desktopStyle(s);
        titles = caption != 3;
        closeButton = option(s, L"CloseButton", 1);
        bar = option(s, L"Bottom", 1);
        opacity = option(s, L"Opacity", 52, 0, 100);
        accent = option(s, L"Accent", 0, 0, 3);
        gap = float(option(s, L"Gap", 20, 8, 80));
        round = float(option(s, L"Radius", 14, 0, 36));
        speed = float(option(s, L"Speed", 28, 0, 50));
        damping = option(s, L"Damping", 88, 50, 140) / 100.f;
        travel = option(s, L"Travel", 110, 100, 180) / 100.f;
    }
};
