#include "shell.hpp"
#include <cstdio>
#include <dwmapi.h>
int main(int argc, char **argv) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DesktopShell s;
    if (FAILED(s.connect()) || FAILED(s.sync()) || s.spaces.size() < 2)
        return 1;
    int first = s.current, next = first == 0 ? 1 : 0;
    printf("build=%lu count=%zu current=%d target=%d\n", s.build, s.ids.size(), first + 1, next + 1);
    auto orig = s.spaces[first], dest = s.spaces[next];
    HWND host = FindWindow(L"TaskViewX.Controller.1", nullptr);
    for (int i = 0; i < int(s.spaces.size()); i++) {
        GUID id = s.ids[i];
        printf("desktop %d %08lx\n", i + 1, id.Data1);
    }
    if (argc < 2)
        return 0;
    if (std::string(argv[1]) == "local") {
        HWND win = CreateWindowEx(WS_EX_APPWINDOW, L"STATIC", L"TaskViewX.FocusFixture", WS_OVERLAPPEDWINDOW,
                                  100, 100, 400, 200, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
        ShowWindow(win, SW_SHOWNOACTIVATE);
        // Foreground flashing can also post WM_TIMER with window timer ID 1.
        auto timer = SetTimer(nullptr, 0, 16000, nullptr);
        if (!timer)
            return 5;
        MSG msg;
        while (IsWindow(win) && GetMessage(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_TIMER && !msg.hwnd && msg.wParam == timer)
                break;
            DispatchMessage(&msg);
        }
        return 0;
    }
    if (std::string(argv[1]) == "fixture") {
        auto w = CreateWindowEx(WS_EX_APPWINDOW, L"STATIC", L"TaskViewX   /   Desktop 2   /   Live test",
                                WS_OVERLAPPEDWINDOW | SS_CENTER | SS_CENTERIMAGE, 70, 200, 1150, 900, nullptr,
                                nullptr, GetModuleHandle(nullptr), nullptr);
        ShowWindow(w, SW_SHOWNOACTIVATE);
        UpdateWindow(w);
        HRESULT hr = s.api->MoveWindowToDesktop(w, s.ids[next]);
        printf("fixture move=%08lx\n", hr);
        fflush(stdout);
        SetTimer(w, 1, 14500, nullptr);
        MSG msg;
        while (GetMessage(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_TIMER && msg.wParam == 1)
                break;
            DispatchMessage(&msg);
        }
        DestroyWindow(w);
        return 0;
    }
    if (std::string(argv[1]) != "switch")
        return 2;
    auto jump = [&](Space *d) {
        auto hr = s.m->Go(d);
        printf("Go=%08lx ", hr);
        for (int t : {50, 350, 350}) {
            Sleep(t);
            s.sync();
            DWORD cloak = 0;
            DwmGetWindowAttribute(host, DWMWA_CLOAKED, &cloak, sizeof cloak);
            printf("current=%d host_cloak=%lu ", s.current + 1, cloak);
        }
        puts("");
        return s.current;
    };
    int result = jump(dest.get());
    if (result == next)
        jump(orig.get());
    return result == next && s.current == first ? 0 : 3;
}
