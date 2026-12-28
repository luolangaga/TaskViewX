#pragma once
#include <uiautomation.h>
#include <memory>
#include <atomic>
#pragma comment(lib, "oleaut32.lib")
struct TaskButton {
    HWND tray{};
    RECT bounds{}, bar{};
    bool hit(POINT pt) const {
        RECT now{};
        return tray && PtInRect(&bounds, pt) && GetWindowRect(tray, &now) && EqualRect(&now, &bar) &&
               GetAncestor(WindowFromPoint(pt), GA_ROOT) == tray;
    }
    static TaskButton findButton(IUIAutomation *u, HWND h, IUIAutomationTogglePattern **toggle = nullptr) {
        TaskButton out{};
        winrt::com_ptr<IUIAutomationElement> root, button;
        winrt::com_ptr<IUIAutomationCondition> match;
        VARIANT id{};
        id.vt = VT_BSTR;
        id.bstrVal = SysAllocString(L"TaskViewButton");
        HRESULT hr = u->CreatePropertyCondition(UIA_AutomationIdPropertyId, id, match.put());
        VariantClear(&id);
        if (SUCCEEDED(hr) && SUCCEEDED(u->ElementFromHandle(h, root.put())) && root &&
            SUCCEEDED(root->FindFirst(TreeScope_Descendants, match.get(), button.put())) && button &&
            SUCCEEDED(button->get_CurrentBoundingRectangle(&out.bounds)) && !IsRectEmpty(&out.bounds) &&
            GetWindowRect(h, &out.bar))
            out.tray = h;
        if (toggle && out.tray)
            button->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(toggle));
        return out;
    }
};
using Buttons = std::vector<TaskButton>;
inline std::atomic<std::shared_ptr<Buttons>> buttons;
inline std::atomic<HWND> buttonOwner{};
inline constexpr UINT ButtonRefresh = WM_APP + 90;
inline HANDLE shellWake{};
inline constexpr UINT shellEntered = WM_APP + 125;
inline bool nativeOverview(HWND h) {
    if (!h || GetForegroundWindow() != h || !IsWindowVisible(h))
        return false;
    DWORD pid{}, shellPid{};
    GetWindowThreadProcessId(h, &pid);
    GetWindowThreadProcessId(GetShellWindow(), &shellPid);
    if (!pid || pid != shellPid)
        return false;
    wchar_t cls[100]{}, title[120]{};
    GetClassName(h, cls, 100);
    GetWindowText(h, title, 120);
    return !wcscmp(cls, L"XamlExplorerHostIslandWindow") &&
           (!wcscmp(title, L"任务视图") || !wcscmp(title, L"工作檢視") || !_wcsicmp(title, L"Task View"));
}
#include "dock.hpp"
inline void watchButtons(HANDLE stop) {
    winrt::init_apartment();
    winrt::com_ptr<IUIAutomation> u;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(u.put()))))
        return;
    DesktopShell dockShell;
    dockShell.connect();
    HANDLE events[]{stop, shellWake, dockWake};
    winrt::com_ptr<IUIAutomationTogglePattern> toggle;
    do {
        auto list = std::make_shared<Buttons>();
        auto dock = std::make_shared<DockSnapshot>();
        for (auto name : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
            HWND bar = nullptr;
            while ((bar = FindWindowEx(nullptr, bar, name, nullptr))) {
                auto button = TaskButton::findButton(
                    u.get(), bar, !wcscmp(name, L"Shell_TrayWnd") ? toggle.put() : nullptr);
                if (animateMinimize)
                    readDock(u.get(), bar, *dock, dockShell.build == 26300 ? dockShell.views.get() : nullptr);
                if (button.tray)
                    list->push_back(button);
            }
        }
        dock->stamp = GetTickCount64();
        dockSnapshot.store(dock);
        buttons.store(list);
        if (auto window = buttonOwner.load())
            PostMessage(window, ButtonRefresh, 0, 0);
        auto reason = WaitForMultipleObjects(shellWake ? (dockWake ? 3 : 2) : 1, events, FALSE, 1800);
        if (reason == WAIT_OBJECT_0 + 2) {
            if (WaitForSingleObject(stop, 85) == WAIT_OBJECT_0)
                return;
            continue;
        }
        if (reason == WAIT_OBJECT_0 + 1 && toggle) {
            HWND h = GetForegroundWindow();
            for (int i = 0; i < 10 && nativeOverview(h); ++i) {
                ToggleState state{};
                if (SUCCEEDED(toggle->get_CurrentToggleState(&state)) && state == ToggleState_On &&
                    nativeOverview(h)) {
                    if (SUCCEEDED(toggle->Toggle())) {
                        for (int j = 0; j < 48; ++j) {
                            if (WaitForSingleObject(stop, 8) == WAIT_OBJECT_0)
                                return;
                            if (!nativeOverview(h) && SUCCEEDED(toggle->get_CurrentToggleState(&state)) &&
                                state == ToggleState_Off) {
                                if (auto owner = buttonOwner.load())
                                    PostMessage(owner, shellEntered, 0, 0);
                                break;
                            }
                        }
                    }
                    break;
                }
                if (WaitForSingleObject(stop, 10) == WAIT_OBJECT_0)
                    return;
            }
        } else if (reason != WAIT_TIMEOUT && reason != WAIT_OBJECT_0 + 1)
            return;
    } while (true);
}

// This non-activating hit surface is restricted to UIA's TaskViewButton bounds.
// It lets the pointer move normally without triggering Explorer's hover flyout.
struct ButtonSurface {
    static constexpr auto name = L"TaskViewX.TaskButton.06";
    std::vector<HWND> surfaces;
    static LRESULT CALLBACK onButton(HWND w, UINT msg, WPARAM a, LPARAM b) {
        if (msg == WM_MOUSEACTIVATE)
            return MA_NOACTIVATE;
        if (msg == WM_LBUTTONDOWN) {
            SetCapture(w);
            return 0;
        }
        if (msg == WM_LBUTTONUP && GetCapture() == w) {
            ReleaseCapture();
            POINT pt{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
            RECT r{};
            if (GetClientRect(w, &r) && PtInRect(&r, pt)) {
                if (auto target = buttonOwner.load())
                    PostMessage(target, WIN, 0, 0);
            }
            return 0;
        }
        if (msg == WM_MOUSEMOVE) {
            TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, w, 0};
            TrackMouseEvent(&e);
            SetLayeredWindowAttributes(w, 0, 25, LWA_ALPHA);
            return 0;
        }
        if (msg == WM_MOUSELEAVE)
            SetLayeredWindowAttributes(w, 0, 1, LWA_ALPHA);
        return DefWindowProc(w, msg, a, b);
    }
    void refresh() {
        auto list = buttons.load();
        if (!list)
            return;
        auto inst = GetModuleHandle(nullptr);
        WNDCLASS cls{};
        cls.hInstance = inst;
        cls.lpfnWndProc = onButton;
        cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
        cls.hbrBackground = GetSysColorBrush(COLOR_HIGHLIGHT);
        cls.lpszClassName = name;
        if (surfaces.empty())
            RegisterClass(&cls);
        size_t used = 0;
        for (auto &b : *list) {
            RECT live{}, r = b.bounds;
            if (!IsWindowVisible(b.tray) || !GetWindowRect(b.tray, &live) || !EqualRect(&live, &b.bar) ||
                !IntersectRect(&r, &live, &b.bounds))
                continue;
            POINT pt{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
            HWND over = GetAncestor(WindowFromPoint(pt), GA_ROOT);
            if (over != b.tray && std::find(surfaces.begin(), surfaces.end(), over) == surfaces.end())
                continue;
            if (used == surfaces.size()) {
                HWND w = CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TOPMOST,
                                        name, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
                if (!w)
                    continue;
                SetLayeredWindowAttributes(w, 0, 1, LWA_ALPHA);
                surfaces.push_back(w);
            }
            auto w = surfaces[used++];
            RECT old{};
            if (over != w || !GetWindowRect(w, &old) || !EqualRect(&r, &old)) {
                // Keep above the taskbar, but below any topmost window that covers it.
                HWND before = GetWindow(b.tray, GW_HWNDPREV);
                if (!before || before == w || !(GetWindowLong(before, GWL_EXSTYLE) & WS_EX_TOPMOST))
                    before = HWND_TOPMOST;
                SetWindowPos(w, before, r.left, r.top, r.right - r.left, r.bottom - r.top,
                             SWP_NOACTIVATE | SWP_SHOWWINDOW);
            }
        }
        while (surfaces.size() > used) {
            DestroyWindow(surfaces.back());
            surfaces.pop_back();
        }
    }
    void close() {
        buttonOwner = nullptr;
        for (auto w : surfaces)
            DestroyWindow(w);
        surfaces.clear();
    }
};
inline ButtonSurface taskButtons;
