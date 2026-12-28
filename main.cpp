#include "view.hpp"
#include "menu.hpp"
#include <windowsx.h>
#include <shldisp.h>
#include "taskbar.hpp"
#include <atomic>
#include <mutex>
#include <deque>
#include <thread>
#include <cstdio>
#include <commdlg.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <strsafe.h>
#include <evntprov.h>
#include <TraceLoggingProvider.h>
TRACELOGGING_DEFINE_PROVIDER(provider, "TaskViewX",
                             (0xa7a16184, 0x384a, 0x4521, 0xa1, 0x8d, 0x55, 0x66, 0xa3, 0xbc, 0x21, 0x05));
#include "minimize.hpp"
#include "gesture_recovery.hpp"
GestureRecovery recovery;
MinimizeMotion minimizeMotion;

Overview overview;
Pad pad, screenPad;
HWND screenWindow{};
std::atomic<bool> receiveScreen{};
std::atomic<unsigned> screenReports{}, screenMulti{};
unsigned shellRouted{};
bool usingScreen = false;
Gesture gesture;
HWND host{}, rawWindow{};
NOTIFYICONDATA tray{sizeof tray};
std::atomic<bool> opened = false, enabled = false, ready = false;
std::atomic<int> altCount = 0, winCount = 0;
std::atomic<bool> menuActive{};
bool trial = false;
int axes[5]{};
bool demo = false, testing = false, touching = false;
HANDLE guard{}, quitGuard{};
int frames = 0, valid = 0, nativeEvents = 0;
std::vector<double> samples, touchSamples;
Clock::time_point latestTouch;
bool touchPending = false;
void CALLBACK changes(HWINEVENTHOOK, DWORD event, HWND h, LONG id, LONG child, DWORD, DWORD) {
    if (!h || h == host || id != OBJID_WINDOW)
        return;
    if (event == EVENT_OBJECT_DESTROY) {
        if (child == CHILDID_SELF)
            genie::destroyed(h);
        return;
    }
    if (event == EVENT_SYSTEM_MINIMIZESTART) {
        if (minimizeMotion.armed && h == minimizeMotion.source)
            PostMessage(host, WM_TIMER, minimizeTimer, 0);
        return;
    }
    if (event == EVENT_SYSTEM_FOREGROUND || event == EVENT_OBJECT_SHOW) {
        wchar_t cls[128]{};
        GetClassName(h, cls, 128);
        if (!wcscmp(cls, L"MultitaskingViewFrame") || !wcscmp(cls, L"XamlExplorerHostIslandWindow"))
            nativeEvents++;
        if (enabled && shellWake && nativeOverview(h))
            SetEvent(shellWake);
    }
    if (!overview.visible && !GetParent(h) && !(GetWindowLong(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
        if (event != EVENT_SYSTEM_FOREGROUND)
            overview.quickReuseUntil = 0;
        if (dockWake && animateMinimize && (event == EVENT_OBJECT_SHOW || event == EVENT_OBJECT_HIDE))
            SetEvent(dockWake);
        if (event == EVENT_SYSTEM_FOREGROUND && overview.promote(h))
            return;
        overview.prepared = false;
        SetTimer(host, 44, 140, nullptr);
    }
}
double firstMs = 0;
Clock::time_point triggered;
int pressed = -1, tabDown = -1;
bool held(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }
LRESULT CALLBACK keyboard(int n, WPARAM a, LPARAM b) {
    static bool alt = false, win = false, tab = false, cycling = false, ignore[256]{};
    if (n < 0 || !enabled)
        return CallNextHookEx(nullptr, n, a, b);
    auto &e = *(KBDLLHOOKSTRUCT *)b;
    UINT vk = e.vkCode;
    bool up = (e.flags & LLKHF_UP) != 0;
    if (vk >= 256)
        return CallNextHookEx(nullptr, n, a, b);
    if (vk == VK_LMENU || vk == VK_RMENU || vk == VK_MENU) {
        alt = !up;
        if (up && cycling) {
            cycling = false;
            PostMessage(host, ACCEPT, 1, 0);
        }
    }
    if (vk == VK_LWIN || vk == VK_RWIN)
        win = !up;
    if (up && ignore[vk]) {
        ignore[vk] = false;
        return 1;
    }
    if (vk == VK_TAB) {
        if (up && tab) {
            tab = false;
            return 1;
        }
        if (!up && (win || alt || (e.flags & LLKHF_ALTDOWN) || (opened && !menuActive))) {
            if (win && !tab) {
                PostMessage(host, WIN, 0, 0);
                winCount++;
            } else if (!win) {
                cycling = alt || (e.flags & LLKHF_ALTDOWN);
                PostMessage(host, cycling ? ALT : NEXT, held(VK_SHIFT) ? -1 : 1, 0);
                altCount += cycling ? 1 : 0;
            }
            if (!tab && (win || alt)) {
                // Mask the standalone Start / menu action after consuming the chord.
                INPUT mask[2]{};
                for (auto &i : mask) {
                    i.type = INPUT_KEYBOARD;
                    i.ki.wVk = 0xE8;
                }
                mask[1].ki.dwFlags = KEYEVENTF_KEYUP;
                SendInput(2, mask, sizeof(INPUT));
            }
            tab = true;
            return 1;
        }
    }
    if (!up && vk == VK_ESCAPE && held(VK_CONTROL) && held(VK_SHIFT) && alt) {
        PostMessage(host, STOP, 0, 0);
        return 1;
    }
    if (!menuActive && opened && !up && !win && !held(VK_CONTROL)) {
        UINT msg = 0;
        int arg = 0;
        if (vk == VK_ESCAPE) {
            msg = CANCEL;
            cycling = false;
            KillTimer(host, 81);
        } else if (vk == VK_RETURN)
            msg = ACCEPT;
        else if (vk == VK_RIGHT || vk == VK_DOWN || vk == VK_LEFT || vk == VK_UP) {
            msg = NEXT;
            arg = vk == VK_RIGHT || vk == VK_DOWN ? 1 : -1;
        } else if (vk == VK_DELETE)
            msg = SEARCH, arg = VK_DELETE;
        else if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || vk == VK_BACK || vk == VK_SPACE)
            msg = SEARCH, arg = vk;
        if (msg) {
            PostMessage(host, msg, arg, msg == NEXT ? vk : 0);
            ignore[vk] = true;
            return 1;
        }
    }
    return CallNextHookEx(nullptr, n, a, b);
}
constexpr UINT taskbarExit = WM_APP + 91;
bool taskbarPoint(POINT pt) {
    HWND root = GetAncestor(WindowFromPoint(pt), GA_ROOT);
    wchar_t cls[80]{};
    return root && GetClassName(root, cls, 80) &&
           (!wcscmp(cls, L"Shell_TrayWnd") || !wcscmp(cls, L"Shell_SecondaryTrayWnd"));
}
LRESULT CALLBACK mouseHook(int code, WPARAM msg, LPARAM data) {
    static bool caught = false;
    static DockTarget restoring{}, minimizing{};
    static CaptionPress caption{};
    if (code == HC_ACTION && enabled) {
        if (msg == WM_LBUTTONUP && caption.window) {
            auto pt = reinterpret_cast<MSLLHOOKSTRUCT *>(data)->pt;
            PostMessage(host, finishDockPress, (WPARAM)caption.window, caption.hit(pt));
            caption = {};
            return 1;
        }
        if (msg == WM_LBUTTONUP && minimizing.window) {
            auto target = minimizing;
            minimizing = {};
            auto pt = reinterpret_cast<MSLLHOOKSTRUCT *>(data)->pt;
            bool confirm = target.valid() && PtInRect(&target.button, pt) &&
                           GetForegroundWindow() == target.window &&
                           GetAncestor(WindowFromPoint(pt), GA_ROOT) == target.tray;
            PostMessage(host, finishDockPress, (WPARAM)target.window, confirm);
            return 1;
        }
        if (msg == WM_LBUTTONUP && restoring.window) {
            auto target = restoring;
            restoring = {};
            auto pt = reinterpret_cast<MSLLHOOKSTRUCT *>(data)->pt;
            if (target.valid() && PtInRect(&target.button, pt) && IsIconic(target.window))
                PostMessage(host, dockRestore, (WPARAM)target.window, MAKELPARAM(pt.x, pt.y));
            return 1;
        }
        if (msg == WM_LBUTTONUP && caught) {
            caught = false;
            return 1;
        }
        if (msg == WM_LBUTTONDOWN) {
            caught = false;
            restoring = {};
            minimizing = {};
            caption = {};
            auto list = buttons.load();
            if (list)
                for (auto &button : *list)
                    if (button.hit(((MSLLHOOKSTRUCT *)data)->pt) && PostMessage(host, WIN, 0, 0)) {
                        caught = true;
                        return 1;
                    }
            if (animateMinimize && !opened && !menuActive) {
                auto pt = reinterpret_cast<MSLLHOOKSTRUCT *>(data)->pt;
                if (!held(VK_CONTROL) && !held(VK_SHIFT) && !held(VK_MENU) && !held(VK_LWIN) &&
                    !held(VK_RWIN)) {
                    if (dockLookup(nullptr, pt, restoring))
                        return 1;
                    DockTarget candidate{};
                    HWND fg = GetForegroundWindow();
                    CaptionPress control{};
                    if (genieClicks && control.identify(fg, pt) &&
                        PostMessage(host, beginCaptionPress, (WPARAM)fg, 0)) {
                        caption = control;
                        return 1;
                    }
                    if (genieClicks && fg && !IsIconic(fg) && dockLookup(fg, pt, candidate) &&
                        candidate.single && PtInRect(&candidate.button, pt) &&
                        GetAncestor(WindowFromPoint(pt), GA_ROOT) == candidate.tray &&
                        !dockFlyout(candidate) && !IsHungAppWindow(fg) &&
                        PostMessage(host, beginDockPress, (WPARAM)fg, MAKELPARAM(pt.x, pt.y))) {
                        minimizing = candidate;
                        return 1;
                    }
                }
                PostMessage(host, minimizePress, 0, MAKELPARAM(pt.x, pt.y));
            }
            // Leave the original click intact. Explorer owns the target and the foreground.
            if (opened || IsWindowVisible(host))
                if (taskbarPoint(((MSLLHOOKSTRUCT *)data)->pt))
                    PostMessage(host, taskbarExit, 0, 0);
        }
    }
    return CallNextHookEx(nullptr, code, msg, data);
}
// Raw Input has a dedicated message pump independent of
// desktop COM calls, thumbnail enumeration, WinUI layout and vsync.
constexpr UINT touchBatch = WM_APP + 119;
struct ContactFrame {
    int count;
    float x, y;
    unsigned mask;
    ULONGLONG time;
    bool screen = false;
};
std::mutex padLock;
std::deque<ContactFrame> contactQueue;
std::atomic<unsigned> reportCount{};
std::atomic<bool> receivePad{}, padReady{};
std::atomic<unsigned> repairs{}, packets{};
unsigned resets{}, batches{}, worstWait{};
std::atomic<ULONGLONG> lastReport{}, lastMulti{};
ULONGLONG lastAxis{};
unsigned stalledBatches{}, hiddenFrames{};
bool registeredPad(HWND sink) {
    RAWINPUTDEVICE devices[32]{};
    UINT count = 32;
    if (GetRegisteredRawInputDevices(devices, &count, sizeof(RAWINPUTDEVICE)) == UINT(-1)) {
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER)
            return false;
        std::vector<RAWINPUTDEVICE> all(count);
        if (GetRegisteredRawInputDevices(all.data(), &count, sizeof(RAWINPUTDEVICE)) == UINT(-1))
            return false;
        for (auto &d : all)
            if (d.usUsagePage == 13 && d.usUsage == 5 && d.hwndTarget == sink &&
                (d.dwFlags & RIDEV_INPUTSINK))
                return true;
        return false;
    }
    for (UINT i = 0; i < count; ++i) {
        auto d = devices[i];
        if (d.usUsagePage == 13 && d.usUsage == 5 && d.hwndTarget == sink && (d.dwFlags & RIDEV_INPUTSINK))
            return true;
    }
    return false;
}
void repairPad(HWND h) {
    if (!registeredPad(h) && padSink(h)) {
        ++repairs;
        PostMessage(host, WM_INPUT_DEVICE_CHANGE, GIDC_REMOVAL, 0);
    }
}
LRESULT CALLBACK inputProc(HWND h, UINT msg, WPARAM a, LPARAM b) {
    bool screen = h == screenWindow;
    auto &sensor = screen ? screenPad : pad;
    if (msg == WM_TIMER && a == 1 && receivePad) {
        repairPad(h);
        static HWND previous{};
        auto fg = GetForegroundWindow();
        if (fg != previous || (fg && IsHungAppWindow(fg))) {
            previous = fg;
            PostMessage(host, GestureRecovery::refresh, 0, 0);
        }
        return 0;
    }
    if (msg == WM_INPUT_DEVICE_CHANGE && a == GIDC_REMOVAL && HANDLE(b) == sensor.device) {
        sensor.device = nullptr;
        PostMessage(host, WM_INPUT_DEVICE_CHANGE, a, b);
    }
    if (msg == WM_INPUT && (screen ? receiveScreen : receivePad)) {
        if (!screen)
            ++packets;
        sensor.read(b, [screen](int n, float x, float y, unsigned ids) {
            if (screen) {
                screenReports = screenPad.reports;
                if (n >= 3)
                    ++screenMulti;
            } else {
                reportCount = pad.reports;
                auto tick = GetTickCount64();
                lastReport = tick;
                if (n >= 3)
                    lastMulti = tick;
            }
            std::lock_guard lock(padLock);
            if (contactQueue.empty() && !PostMessage(host, touchBatch, 0, 0))
                return;
            auto now = GetTickCount64();
            if (contactQueue.size() >= 512) {
                contactQueue.clear();
                contactQueue.push_back({-1, 0, 0, 0, now});
            }
            contactQueue.push_back({n, x, y, ids, now, screen});
        });
    }
    return DefWindowProc(h, msg, a, b);
}
void padThread() {
    WNDCLASS raw{};
    raw.lpfnWndProc = inputProc;
    raw.hInstance = GetModuleHandle(nullptr);
    raw.lpszClassName = L"TaskViewX.Input";
    RegisterClass(&raw);
    rawWindow =
        CreateWindow(raw.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, raw.hInstance, nullptr);
    if (rawWindow)
        SetTimer(rawWindow, 1, 350, nullptr);
    if (GetSystemMetrics(SM_MAXIMUMTOUCHES) >= 3)
        screenWindow = CreateWindow(raw.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                    raw.hInstance, nullptr);
    padReady = true;
    MSG m;
    while (GetMessage(&m, nullptr, 0, 0) > 0)
        DispatchMessage(&m);
    if (screenWindow)
        DestroyWindow(screenWindow);
    if (rawWindow)
        DestroyWindow(rawWindow);
}
void hookThread() {
    MSG msg;
    PeekMessage(&msg, nullptr, 0, 0, PM_NOREMOVE);
    auto h = SetWindowsHookEx(WH_KEYBOARD_LL, keyboard, GetModuleHandle(nullptr), 0);
    enabled = !!h;
    ready = true;
    if (!h)
        return;
    auto mouse = SetWindowsHookEx(WH_MOUSE_LL, mouseHook, GetModuleHandle(nullptr), 0);
    while (GetMessage(&msg, nullptr, 0, 0) > 0)
        DispatchMessage(&msg);
    if (mouse)
        UnhookWindowsHookEx(mouse);
    UnhookWindowsHookEx(h);
}
void settings() {
    ShellExecute(nullptr, L"open", exe(L"TaskViewX.Settings.exe").c_str(), nullptr, nullptr, SW_SHOW);
}
void reload() {
    HWND keep = overview.chosen();
    int index = overview.selected;
    overview.enumerate();
    if (overview.style.previews())
        overview.miniatures();
    overview.layout(false);
    overview.restoreSelection(keep, index);
    overview.queue();
}
void report(HRESULT result) {
    if (FAILED(result) && !menuActive.exchange(true)) {
        int status = showFluent(host, {}, overview.quickLight, {},
                                L"Windows 未完成该操作。请检查窗口权限和系统版本。");
        menuActive = false;
        if (status >= 0)
            return;
    }
    if (FAILED(result))
        MessageBox(host, L"Windows 未完成该操作。请检查窗口权限和系统版本。", L"TaskViewX", MB_ICONWARNING);
}
void stopTouch() {
    touching = false;
    receivePad = false;
    recovery.close();
    {
        std::lock_guard lock(padLock);
        contactQueue.clear();
    }
    gesture = {};
    if (quitGuard) {
        SetEvent(quitGuard);
        CloseHandle(quitGuard);
        quitGuard = nullptr;
    }
    if (guard) {
        WaitForSingleObject(guard, 2500);
        CloseHandle(guard);
        guard = nullptr;
    }
}
bool beginTouch() {
    if (!rawWindow || !padSink(rawWindow) || overview.shell.build != 26300)
        return false;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    quitGuard = CreateEvent(&sa, TRUE, FALSE, nullptr);
    HANDLE ok = CreateEvent(&sa, TRUE, FALSE, nullptr);
    HANDLE parent = OpenProcess(SYNCHRONIZE, TRUE, GetCurrentProcessId());
    if (!parent || !ok || !quitGuard) {
        if (ok)
            CloseHandle(ok);
        if (parent)
            CloseHandle(parent);
        stopTouch();
        return false;
    }
    auto path = exe(L"TaskViewX.exe");
    wstring args = L"\"" + path + L"\" --guard " + std::to_wstring(size_t(parent)) + L" " +
                   std::to_wstring(size_t(quitGuard)) + L" " + std::to_wstring(size_t(ok));
    STARTUPINFO si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (CreateProcess(path.c_str(), args.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        guard = pi.hProcess;
        CloseHandle(pi.hThread);
        HANDLE list[]{ok, guard};
        touching = WaitForMultipleObjects(2, list, FALSE, 3500) == WAIT_OBJECT_0;
    }
    CloseHandle(ok);
    CloseHandle(parent);
    if (!touching)
        stopTouch();
    receivePad = touching;
    return touching;
}
int supervise(LPWSTR args) {
    size_t p = 0, q = 0, r = 0;
    if (swscanf_s(args, L"--guard %zu %zu %zu", &p, &q, &r) != 3)
        return 1;
    HANDLE waits[]{HANDLE(p), HANDLE(q)};
    HANDLE mutex = CreateMutex(nullptr, TRUE, L"Local\\TaskViewX.PadLease");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS)
        return 2;
    Lease lease;
    if (lease.acquire()) {
        SetEvent(HANDLE(r));
        WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    }
    return lease.restore() ? 0 : 3;
}
#include "menu_actions.hpp"
void chord(WORD modifier) {
    INPUT in[4]{};
    int j = 0;
    for (auto &i : in) {
        i.type = INPUT_KEYBOARD;
        i.ki.wVk = j == 0 || j == 3 ? modifier : VK_TAB;
        i.ki.dwFlags = j >= 2 ? KEYEVENTF_KEYUP : 0;
        j++;
    }
    SendInput(4, in, sizeof(INPUT));
}
void resetPadInteraction() {
    ++resets;
    gesture = {};
    auto &v = overview;
    if (v.dragging) {
        v.desktopGoal = -1;
        v.exitDesktop = {};
        v.activate = nullptr;
        v.hide();
        opened = false;
    }
}
void syncInput() {
    if (touching && rawWindow && !registeredPad(rawWindow)) {
        if (receivePad)
            PostMessage(rawWindow, WM_TIMER, 1, 0);
        else
            repairPad(rawWindow);
    }
}
unsigned liveRealigns = 0;
bool shellHidden(HWND h) {
    DWORD cloak{};
    return h && SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof cloak)) &&
           (cloak & DWM_CLOAKED_SHELL);
}
void syncOverlay() {
    auto &v = overview;
    // The HID sink must remain recoverable even if Explorer is unavailable.
    syncInput();
    if (v.visible && !shellHidden(host) && !shellHidden(v.focus.window))
        return;
    if (v.visible && (!v.shell.api || !v.shell.m))
        return;
    if ((!v.shell.api || !v.shell.m) && FAILED(v.shell.sync()))
        return;
    com_ptr<Space> current;
    GUID id{};
    if (FAILED(v.shell.m->Current(current.put())) || !current || FAILED(current->Id(&id))) {
        if (v.visible || FAILED(v.shell.sync()))
            return;
        id = v.shell.ids[v.shell.current];
    }
    static GUID previous{};
    bool changed = previous != id;
    previous = id;
    if (changed)
        v.prepared = false;
    for (HWND h : {host, v.focus.window}) {
        if (!h)
            continue;
        DWORD cloak{};
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof cloak);
        if (cloak & DWM_CLOAKED_SHELL) {
            HRESULT hr = v.shell.api->MoveWindowToDesktop(h, id);
            if (SUCCEEDED(hr) && v.visible) {
                ++liveRealigns;
                v.queue();
            }
            TraceLoggingWrite(provider, "RealignOverlay", TraceLoggingInt32(hr, "HRESULT"));
        }
    }
}
LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM a, LPARAM b) {
    auto &v = overview;
    auto &s = v.shell;
    try {
        if (menuActive && ((msg >= ALT && msg <= REFRESH && msg != STOP && msg != CONFIG) ||
                           (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) ||
                           (msg == WM_TIMER && (a == 42 || a == 44 || a == 50 || a == 81))))
            return 0;
        switch (msg) {
        case GestureRecovery::refresh:
            if (touching && !demo && !testing) {
                // Ghost can cut off raw input without sending a final lift.
                // Clear only an abandoned interaction, never a stationary live swipe.
                if (gesture.axis && !usingScreen && GetTickCount64() - lastReport.load() > 350 &&
                    GestureRecovery::isGhost(GetForegroundWindow()))
                    resetPadInteraction();
                recovery.update(v.visible || menuActive);
                if (recovery.popup)
                    SetTimer(w, 155, 350, nullptr);
            }
            return 0;
        case beginCaptionPress: {
            HWND h = HWND(a);
            RECT frame{};
            if (genieClicks && !v.visible && !menuActive && GetForegroundWindow() == h &&
                GetWindowRect(h, &frame)) {
                DockTarget dock{};
                dockLookup(h, {}, dock);
                ++minimizeMotion.matches;
                minimizeMotion.begin(w, h, frame, dock, false, false, true);
            }
            return 0;
        }
        case beginDockPress:
            if (genieClicks && !v.visible && !menuActive && GetForegroundWindow() == HWND(a))
                minimizeMotion.prepare(w, {GET_X_LPARAM(b), GET_Y_LPARAM(b)});
            return 0;
        case finishDockPress:
            if (b)
                minimizeMotion.commitMinimize(HWND(a));
            else if (minimizeMotion.source == HWND(a) && !minimizeMotion.expanding && !minimizeMotion.playing)
                minimizeMotion.reset();
            return 0;
        case dockRestore: {
            DockTarget target{};
            POINT pt{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
            if (dockLookup(HWND(a), pt, target) && target.single && PtInRect(&target.button, pt) &&
                IsIconic(target.window)) {
                if (!animateMinimize || v.visible || menuActive || !minimizeMotion.expand(w, target))
                    v.focusTarget(target.window);
            }
            return 0;
        }
        case minimizePress:
            if (animateMinimize && !v.visible && !menuActive)
                minimizeMotion.prepare(w, {GET_X_LPARAM(b), GET_Y_LPARAM(b)});
            return 0;
        case WM_APP + 124:
            switch (a) {
            case 0:
                return packets.load();
            case 1:
                return reportCount.load();
            case 2:
                return batches;
            case 3:
                return repairs.load();
            case 4:
                return resets;
            case 5:
                return worstWait;
            case 6:
                return gesture.axis | (v.dragging ? 16 : 0) | (v.visible ? 32 : 0) | (v.verifying ? 64 : 0);
            case 7:
                return registeredPad(rawWindow);
            case 9:
                return screenReports.load();
            case 10:
                return screenMulti.load();
            case 11:
                return shellRouted;
            case 22:
                return minimizeMotion.starts;
            case 23:
                return minimizeMotion.completed;
            case 24:
                return minimizeMotion.frames;
            case 25:
                return minimizeMotion.armed;
            case 26:
                return animateMinimize.load();
            case 27:
                return minimizeMotion.matches;
            case 28:
                return recovery.offers;
            case 29:
                return recovery.activations;
            case 30:
                return minimizeMotion.lastBandCount;
            case 31:
                return minimizeMotion.mapped;
            case 32:
                return minimizeMotion.expansions;
            case 33:
                return minimizeMotion.maxGap;
            case 34:
                return minimizeMotion.lastX;
            case 35:
                return minimizeMotion.lastY;
            case 36: {
                auto dock = dockSnapshot.load();
                return dock ? dock->targets.size() : 0;
            }
            case 37:
                return minimizeMotion.lastMs;
            case 38:
                return genie::cachedWindows();
            case 39:
                return genie::cacheBytes(false);
            case 40:
                return genie::cacheBytes(true);
            case 41:
                return minimizeMotion.captures;
            case 42:
                return minimizeMotion.misses;
            case 43:
                return minimizeMotion.reused;
            case 17:
                return lastReport ? GetTickCount64() - lastReport.load() : 0;
            case 18:
                return lastMulti ? GetTickCount64() - lastMulti.load() : 0;
            case 19:
                return lastAxis ? GetTickCount64() - lastAxis : 0;
            case 20:
                return stalledBatches;
            case 21:
                return hiddenFrames;
            case 13:
                return v.focusMisses;
            case 14:
                return v.desktopTimeouts;
            case 15:
                return liveRealigns;
            case 16:
                return shellHidden(w);
            case 12:
                return receiveScreen ? 1 : 0;
            case 8:
                return axes[1] + axes[2] + axes[3] + axes[4];
            default:
                return 0;
            }
        case controllerStatus:
            return 4 | (enabled ? 1 : 0) | (touching ? 2 : 0);
        case CONFIG:
            animateMinimize = !demo && !testing && option(L"General", L"MinimizeMotion", 0);
            genieClicks = animateMinimize && option(L"General", L"MinimizeStyle", 0, 0, 3) == 3;
            if (dockWake)
                SetEvent(dockWake);
            if (!animateMinimize) {
                minimizeMotion.reset();
                genie::shutdown();
            } else
                SetTimer(w, 160, 150, nullptr);
            if (!v.visible) {
                v.prepared = false;
                SetTimer(w, 44, 80, nullptr);
            }
            if (!demo && !testing) {
                bool wantScreen = screenWindow && option(L"General", L"TouchScreen", 0);
                if (wantScreen != receiveScreen) {
                    RAWINPUTDEVICE device{
                        13, 4, DWORD(wantScreen ? RIDEV_INPUTSINK | RIDEV_DEVNOTIFY : RIDEV_REMOVE),
                        wantScreen ? screenWindow : nullptr};
                    BOOL registered = RegisterRawInputDevices(&device, 1, sizeof device);
                    receiveScreen = wantScreen && registered;
                    if (!receiveScreen && usingScreen)
                        resetPadInteraction();
                    if (wantScreen && !registered) {
                        save(L"General", L"TouchScreen", 0);
                        report(E_FAIL);
                    }
                }
                if (!option(L"General", L"Pad", 0))
                    stopTouch();
                else if (!touching && !beginTouch()) {
                    save(L"General", L"Pad", 0);
                    report(E_FAIL);
                }
            }
            if (v.visible && !v.launching && !v.switching && !v.quickActive && !v.returning) {
                v.style.load(v.alt);
                if (!v.style.previews())
                    v.mini.clear();
                else if (v.mini.empty())
                    v.miniatures();
                v.layout(true);
                v.queue();
            }
            return 0;
        case REFRESH:
            if (v.visible)
                v.hide();
            triggered = Clock::now();
            if (a == 2) {
                v.quick(0, false);
                v.dragging = false;
                v.quickStay = true;
            } else
                v.open(a != 0);
            opened = true;
            SetTimer(w, 81, 5200, nullptr);
            return 0;
        case ALT:
        case WIN:
            if (v.launching)
                v.hide();
            if (v.quickActive || v.returning || v.switching || (v.visible && v.alt != (msg == ALT))) {
                v.desktopGoal = -1;
                v.activate = nullptr;
                v.exitDesktop = {};
                v.hide();
            }
            if (v.closing) {
                v.interruptExit();
                v.open(msg == ALT);
                if (msg == ALT)
                    v.next(int(a));
                opened = true;
                return 0;
            }
            if (!v.visible) {
                triggered = Clock::now();
                TraceLoggingWrite(provider, "Open");
                v.open(msg == ALT);
                if (msg == ALT && int(a) < 0 && !v.shown.empty()) {
                    v.restoreSelection(GetForegroundWindow(), 0);
                    v.next(-1);
                }
            } else if (msg == WIN)
                v.close(false);
            else {
                v.progress.target = 1;
                v.activate = nullptr;
                v.next(int(a));
            }
            opened = v.visible && !v.closing && !v.launching && !v.returning;
            return 0;
        case NEXT:
            if (!v.visible || v.launching || v.closing || v.returning || v.switching)
                return 0;
            if (b)
                v.arrow(int(b));
            else
                v.next(int(a));
            return 0;
        case ACCEPT:
        case CANCEL:
            if (msg == ACCEPT && a == 1 && !v.alt)
                return 0;
            v.close(msg == ACCEPT && !testing && !(a == 1 && v.blockAltRelease));
            opened = false;
            return 0;
        case SEARCH:
            if (!v.visible || v.launching || v.quickActive || v.returning || v.switching || v.closing)
                return 0;
            v.keyboardOwnsSelection();
            if (a == VK_DELETE) {
                if (!v.shown.empty())
                    v.dismissWindow(v.selected);
                return 0;
            }
            if (a == VK_BACK) {
                if (!v.filter.empty())
                    v.filter.pop_back();
            } else if (v.filter.size() < 80)
                v.filter += wchar_t(a);
            v.layout(true);
            v.queue();
            return 0;
        case FRAME: {
            bool first = !IsWindowVisible(w);
            v.frame();
            if (v.strip.deleting != GUID_NULL && v.strip.removal >= 1 && v.visible && !v.closing) {
                auto hr = v.finishRemoval();
                report(hr);
                if (v.visible)
                    reload();
            }
            if (first && v.visible && shellHidden(w)) {
                ++hiddenFrames;
                syncOverlay();
            }
            opened = v.visible && !v.closing && !v.launching && !v.returning;
            frames++;
            if (touchPending && v.visible) {
                touchPending = false;
                if (touchSamples.size() < 4096)
                    touchSamples.push_back(
                        std::chrono::duration<double, std::milli>(Clock::now() - latestTouch).count());
            }
            if (first && v.visible) {
                firstMs = std::chrono::duration<double, std::milli>(Clock::now() - triggered).count();
                valid = 0;
                if (samples.size() < 4096)
                    samples.push_back(firstMs);
                for (auto &i : v.items)
                    valid += !!i->thumb;
                TraceLoggingWrite(provider, "Submitted", TraceLoggingFloat64(firstMs, "DispatchMs"),
                                  TraceLoggingInt32(valid, "Thumbnails"));
            }
            return 0;
        }
        case WM_INPUT_DEVICE_CHANGE:
            resetPadInteraction();
            return 0;
        case touchBatch: {
            std::deque<ContactFrame> framesIn;
            {
                std::lock_guard lock(padLock);
                framesIn.swap(contactQueue);
            }
            if (menuActive) {
                gesture = {};
                return 0;
            }
            if (!framesIn.empty()) {
                ++batches;
                auto delay = GetTickCount64() - framesIn.front().time;
                worstWait = std::max(worstWait, unsigned(delay));
                if (delay >= 250)
                    ++stalledBatches;
                if (delay >= 50)
                    TraceLoggingWrite(provider, "TouchBacklog", TraceLoggingUInt64(delay, "QueuedMs"),
                                      TraceLoggingUInt32(unsigned(framesIn.size()), "Frames"));
            }
            for (auto [n, x, y, mask, tick, screen] : framesIn) {
                if (n >= 0 && (screen ? !receiveScreen : !touching))
                    continue;
                if (n >= 0 && screen != usingScreen) {
                    if (n < 3 || (gesture.axis && tick <= gesture.t + 240))
                        continue;
                    if (gesture.axis)
                        resetPadInteraction();
                    gesture = {};
                    usingScreen = screen;
                }
                if (n < 0) {
                    resetPadInteraction();
                    continue;
                }
                if (n >= 4 && gesture.axis)
                    resetPadInteraction();
                if (n >= 4 || (gesture.lifting && n < 3) || (gesture.lifting && tick <= gesture.t + 160)) {
                    gesture.feed(n, x, y, mask, tick, .28f, [](int, float, float, bool) {});
                    continue;
                }
                if (gesture.lifting)
                    gesture = {};
                // A new set of contacts after a missing lift must not inherit a hidden drag.
                if (gesture.fingers >= 3 && n >= 3 && tick > gesture.t + 240 &&
                    (mask != gesture.ids || n != gesture.contacts || (v.dragging && !IsWindowVisible(w))))
                    resetPadInteraction();
                if (n >= 3 && gesture.fingers < 3) {
                    if (v.dragging && !gesture.axis)
                        resetPadInteraction();
                    if (shellHidden(w))
                        syncOverlay();
                }
                static float dist = .28f;
                static bool once = false;
                static VerticalMotion vertical;
                if (n >= 3 && gesture.fingers < 3) {
                    v.cancelFocus();
                    v.afterDesktop = nullptr;
                    dist = option(L"General", L"Distance", 28, 10, 90) * .01f;
                    once = option(L"General", L"OneSwipe", 0) != 0;
                    vertical = {};
                }
                gesture.feed(n, x, y, mask, tick, std::max(.1f, dist),
                             [&](int axis, float d, float speed, bool end) {
                                 touchPending = true;
                                 latestTouch = Clock::now();
                                 axes[axis]++;
                                 lastAxis = GetTickCount64();
                                 if (!v.visible)
                                     triggered = Clock::now();
                                 if (!end && (v.closing || v.launching || (v.returning && v.handoff > 0)) &&
                                     !v.dragging) {
                                     v.hide();
                                 }
                                 if (!end && v.switching && !v.dragging)
                                     v.hide();
                                 if (axis == 1)
                                     v.verticalInput(d, speed, end, once, vertical);
                                 else
                                     v.touch(axis, d, speed, end);
                                 opened = v.visible && !v.launching && !v.returning;
                             });
            }
            return 0;
        }
        case WM_NCHITTEST:
            if (v.launching || (v.returning && v.handoff > 0))
                return HTTRANSPARENT;
            break;
        case WM_MOUSEACTIVATE:
            return v.visible && !v.switching && !v.returning ? MA_ACTIVATE : MA_NOACTIVATE;
        case WM_CANCELMODE:
        case WM_CAPTURECHANGED:
            if (v.moving >= 0)
                v.finishDrag(-1);
            pressed = tabDown = -1;
            return 0;
        case WM_MOUSEHWHEEL:
        case WM_MOUSEWHEEL: {
            POINT pt{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
            ScreenToClient(w, &pt);
            v.wheel(float(GET_WHEEL_DELTA_WPARAM(a)) / WHEEL_DELTA * (msg == WM_MOUSEHWHEEL ? 1 : -1),
                    float(pt.x), float(pt.y));
            return 0;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MOUSEMOVE: {
            if (!v.visible)
                return 0;
            if (v.returning || v.closing || v.launching || v.strip.deleting != GUID_NULL)
                return 0;
            int item = -1, desk = -1;
            float x = float(GET_X_LPARAM(b)), y = float(GET_Y_LPARAM(b));
            for (int i = 0; i < int(v.shown.size()); i++)
                if (i != v.moving && (v.shown[i]->hit.has(x, y) || v.shown[i]->closeHit.has(x, y)))
                    item = i;
            if (v.quickActive) {
                if (item < 0)
                    item = v.iconAt(x, y);
                v.quickPointer(msg, item);
                opened = v.visible && !v.launching && !v.returning;
                return 0;
            }
            for (int i = 0; i < int(v.tabs.size()); i++)
                if (v.tabs[i].has(x, y))
                    desk = i;
            if (v.style.showBar() && !v.switching) {
                auto &bar = v.strip;
                if (msg == WM_MOUSEMOVE) {
                    int close =
                        desk >= 0 && desk < int(v.tabClose.size()) && v.tabClose[desk].has(x, y) ? desk : -1;
                    if (bar.hot != desk || bar.closeHot != close) {
                        bar.hot = desk;
                        bar.closeHot = close;
                        v.queue();
                    }
                }
                if (bar.bounds.has(x, y) && desk < 0 && GetCapture() != w) {
                    if (msg == WM_LBUTTONDOWN) {
                        int delta = bar.previous.has(x, y) ? -1 : bar.next.has(x, y) ? 1 : 0;
                        bar.move(float(delta), int(v.tabIds.size()));
                        v.queue();
                    }
                    return 0;
                }
                if (desk >= 0)
                    item = -1;
            }
            if (v.switching)
                return 0;
            if (msg == WM_MOUSEMOVE) {
                if (pressed >= 0 && GetCapture() == w) {
                    v.drag(pressed, x, y, desk);
                    return 0;
                }
                if (v.dragging || v.progress.p < .95f)
                    return 0;
                POINT cursor{};
                if (!GetCursorPos(&cursor))
                    return 0;
                POINT local = cursor;
                ScreenToClient(w, &local);
                if (item >= 0 && !v.shown[item]->hit.has(float(local.x), float(local.y)))
                    return 0;
                if (!v.pointerMoved(cursor))
                    return 0;
                if (item >= 0 && item != v.selected) {
                    v.selected = item;
                    v.queue();
                }
                return 0;
            }
            if (msg == WM_RBUTTONUP) {
                if (desk < 0)
                    for (auto &group : v.groups)
                        if (group.count > 1 && group.header.has(x, y + v.scroll.p)) {
                            context(-1, group.first, group.count);
                            return 0;
                        }
                context(desk, item);
                return 0;
            }
            if (msg == WM_LBUTTONDOWN) {
                v.scroll.target = v.scroll.p;
                v.scroll.v = 0;
                v.downX = x;
                v.downY = y;
                pressed = desk >= 0 ? -1 : item;
                tabDown = desk;
                v.strip.down = desk >= 0 && desk < int(v.tabIds.size()) ? v.tabIds[desk] : GUID_NULL;
                v.strip.downClose = desk >= 0 && desk < int(v.tabClose.size()) && v.tabClose[desk].has(x, y);
                if (desk >= 0) {
                    v.strip.scroll.target = v.strip.scroll.p;
                    v.strip.scroll.v = 0;
                }
                SetCapture(w);
                return 0;
            }
            if (pressed < 0 && tabDown < 0 && GetCapture() == w && v.progress.p > .94f) {
                for (auto &group : v.groups)
                    if (group.count > 1 && group.header.has(x, y + v.scroll.p) &&
                        group.header.has(v.downX, v.downY + v.scroll.p)) {
                        ReleaseCapture();
                        v.selectTiles(group);
                        opened = v.visible && !v.closing;
                        return 0;
                    }
            }
            if (GetCapture() != w)
                return 0;
            GUID downId = v.strip.down;
            bool downClose = v.strip.downClose;
            int source = pressed, fromDesk = tabDown;
            bool dragged = v.moving >= 0;
            HWND sourceWindow = source >= 0 && source < int(v.shown.size()) ? v.shown[source]->hwnd : nullptr;
            if (dragged)
                v.finishDrag(desk < 0 ? item : -1);
            ReleaseCapture();
            pressed = source;
            tabDown = fromDesk;
            int n = int(s.spaces.size());
            if (desk >= 0 &&
                (v.tabIds != s.ids || (fromDesk >= 0 && fromDesk < n && downId != v.tabIds[fromDesk]))) {
                pressed = tabDown = -1;
                v.queue();
                return 0;
            }
            if (fromDesk >= 0 && fromDesk < n && desk != fromDesk &&
                (downClose || std::hypot(x - v.downX, y - v.downY) < 6 * v.k)) {
                pressed = tabDown = -1;
                return 0;
            }
            if (dragged && desk < 0) {
                pressed = tabDown = -1;
                return 0;
            }
            if (desk >= 0 && desk < n) {
                if (downClose && tabDown == desk && desk < int(v.tabClose.size()) &&
                    desk < int(v.tabIds.size()) && v.tabClose[desk].has(x, y) &&
                    v.tabClose[desk].has(v.downX, v.downY)) {
                    pressed = tabDown = -1;
                    removeDesktop(v.tabIds[desk]);
                    return 0;
                }
                if (pressed >= 0 && pressed < int(v.shown.size())) {
                    if (sourceWindow && desk != s.current)
                        report(s.move(sourceWindow, desk));
                    reload();
                } else if (tabDown >= 0 && tabDown < n && tabDown != desk) {
                    report(s.m->Reorder(s.spaces[tabDown].get(), desk));
                    s.sync();
                    v.queue();
                } else {
                    if (!downClose && tabDown == desk && downId != GUID_NULL) {
                        v.clickDesktop(downId);
                        opened = false;
                    }
                }
            } else if (desk == n && s.m && (tabDown == n || dragged)) {
                com_ptr<Space> space;
                report(s.m->Create(space.put()));
                s.sync();
                if (space) {
                    space->Id(&v.newDesk);
                    v.insertion = 0;
                    v.last = Clock::now();
                }
                if (dragged && space && sourceWindow) {
                    GUID created{};
                    space->Id(&created);
                    for (int i = 0; i < int(s.ids.size()); i++)
                        if (s.ids[i] == created)
                            report(s.move(sourceWindow, i));
                    reload();
                }
                v.queue();
            } else if (item >= 0 && pressed == item) {
                auto q = v.shown[item];
                if (q->closeHit.has(x, y) && q->closeHit.has(v.downX, v.downY))
                    v.dismissWindow(item);
                else {
                    v.selected = item;
                    v.close(true);
                }
            } else if (item < 0)
                v.close(false);
            pressed = tabDown = -1;
            return 0;
        }
        case TRAY:
            if (b == WM_RBUTTONUP)
                context(-1, -1);
            else if (b == WM_LBUTTONUP)
                settings();
            return 0;
        case taskbarExit:
            KillTimer(w, 47);
            v.pending = nullptr;
            v.activate = nullptr;
            v.afterDesktop = nullptr;
            v.desktopGoal = -1;
            if (v.visible && !v.externalExit)
                v.close(false, true);
            opened = false;
            return 0;
        case shellEntered:
            ++shellRouted;
            if (!v.visible && enabled)
                PostMessage(w, WIN, 0, 0);
            return 0;
        case ButtonRefresh:
            taskButtons.refresh();
            return 0;
        case WM_TIMER:
            if (a == 160) {
                KillTimer(w, 160);
                if (animateMinimize)
                    genie::warm();
                return 0;
            }
            if (a == 155) {
                if (recovery.popup && touching)
                    recovery.update(v.visible || menuActive);
                if (!recovery.popup)
                    KillTimer(w, 155);
                return 0;
            }
            if (a == minimizeTimer) {
                if (v.visible || menuActive)
                    minimizeMotion.reset();
                else
                    minimizeMotion.tick();
                return 0;
            }
            if (a == 48) {
                v.checkDismissal();
                opened = v.visible && !v.closing && !v.launching && !v.returning;
                return 0;
            }
            if (a == 49) {
                v.repeatTouch();
                return 0;
            }

            if (a == 47) {
                v.retryFocus();
                return 0;
            }
            if (a == 46) {
                bool before = v.retried;
                v.checkDesktop();
                if ((!before && v.retried) || !v.verifying)
                    TraceLoggingWrite(provider, "DesktopHandoff", TraceLoggingInt32(v.lastSwitch, "HRESULT"),
                                      TraceLoggingBool(v.retried, "Rechecked"),
                                      TraceLoggingBool(v.verifyExpired, "Expired"),
                                      TraceLoggingUInt32(reportCount.load(), "Reports"));
                if (!v.verifying)
                    syncOverlay();
                if (v.verifyExpired) {
                    v.verifyExpired = false;
                    TraceLoggingWrite(provider, "DesktopUnconfirmed",
                                      TraceLoggingInt32(v.lastSwitch, "HRESULT"));
                    if (!v.visible)
                        SetTimer(w, 44, 80, nullptr);
                }
                return 0;
            }
            if (a == 51) {
                v.checkReturn();
                if (!v.visible)
                    opened = false;
                return 0;
            }
            if (a == 50) {
                KillTimer(w, 50);
                if (!v.visible && !v.gpu.sleeping) {
                    if (!v.gpu.reduced)
                        v.releasePreviews();
                    SetTimer(w, 52, 26000, nullptr);
                }
                return 0;
            }
            if (a == 52) {
                KillTimer(w, 52);
                if (!v.visible && !gesture.axis && v.gpu.reduced && !v.verifying)
                    v.trimIdle();
                return 0;
            }
            if (a == 44) {
                if (minimizeMotion.playing || minimizeMotion.armed) {
                    SetTimer(w, 44, 180, nullptr);
                    return 0;
                }
                KillTimer(w, 44);
                if (!v.visible && !v.verifying && !v.prepared && !gesture.axis && !v.gpu.sleeping &&
                    !v.gpu.reduced)
                    v.warm();
            }
            if (a == 42 && !v.dismiss.hwnd && v.visible && !v.switching && !v.quickActive && !v.returning &&
                !v.dragging && !GetCapture() && v.progress.target > 0) {
                auto old = s.names;
                auto oldIds = s.ids;
                int cur = s.current;
                s.sync();
                if (old != s.names || cur != s.current || oldIds != s.ids) {
                    if (cur != s.current || oldIds != s.ids)
                        reload();
                    v.strip.reveal(s.current, int(s.ids.size()));
                    v.queue();
                }
                for (auto &i : v.items)
                    if (!IsWindow(i->hwnd)) {
                        reload();
                        break;
                    }
            }
            if (a == 43 && touching) {
                if (!v.verifying)
                    syncOverlay();
                else
                    syncInput();
            }
            if (a == 43 && guard && WaitForSingleObject(guard, 0) == WAIT_OBJECT_0) {
                stopTouch();
                Lease{}.restore();
            }
            if (a == 80) {
                KillTimer(w, 80);
                chord(VK_LWIN);
            }
            if (a == 81) {
                KillTimer(w, 81);
                v.close(false);
            }
            if (a == 82) {
                KillTimer(w, 82);
                PostMessage(w, STOP, 0, 0);
            }
            if (a == 83) {
                KillTimer(w, 83);
                chord(VK_LMENU);
            }
            if (a == 84) {
                PostMessage(w, v.visible ? CANCEL : WIN, 0, 0);
            }
            return 0;
        case WM_QUERYENDSESSION:
            return TRUE;
        case WM_ENDSESSION:
            if (!a)
                return 0;
            [[fallthrough]];
        case WM_CLOSE:
        case STOP:
            PostQuitMessage(0);
            return 0;
        }
    } catch (...) {
        TraceLoggingWrite(provider, "ControllerException", TraceLoggingUInt32(msg, "Message"));
        PostQuitMessage(1);
        return 0;
    }
    return DefWindowProc(w, msg, a, b);
}
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR args, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    if (wcsstr(args, L"--guard") == args)
        return supervise(args);
    if (!wcscmp(args, L"--stop") || !wcscmp(args, L"--restore")) {
        if (HWND h = FindWindow(engine, nullptr)) {
            DWORD pid{};
            GetWindowThreadProcessId(h, &pid);
            HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
            PostMessage(h, STOP, 0, 0);
            if (p) {
                WaitForSingleObject(p, 4000);
                CloseHandle(p);
            }
        }
        if (!wcscmp(args, L"--restore")) {
            if (GetFileAttributes(ini.c_str()) != INVALID_FILE_ATTRIBUTES)
                save(L"General", L"Pad", 0);
            RegDeleteKeyValue(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                              L"TaskViewX");
            HANDLE lock = CreateMutex(nullptr, TRUE, L"Local\\TaskViewX.PadLease");
            if (lock && GetLastError() != ERROR_ALREADY_EXISTS)
                Lease{}.restore();
            if (lock)
                CloseHandle(lock);
        }
        return 0;
    }
    if (!wcscmp(args, L"--show") || !wcscmp(args, L"--switch")) {
        auto h = FindWindow(engine, nullptr);
        if (!h)
            return 2;
        DWORD pid{};
        GetWindowThreadProcessId(h, &pid);
        AllowSetForegroundWindow(pid);
        return PostMessage(h, !wcscmp(args, L"--show") ? WIN : ALT, 1, 0) ? 0 : 3;
    }
    trial = !wcscmp(args, L"--trial");
    demo = trial || wcsstr(args, L"--demo") || wcsstr(args, L"--bench");
    testing = wcsstr(args, L"--test") != nullptr;
    if (!*args) {
        settings();
        return 0;
    }
    auto mutex = CreateMutex(nullptr, TRUE, L"Local\\TaskViewX.Controller");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (auto h = FindWindow(engine, nullptr))
            PostMessage(h, demo ? REFRESH : CONFIG,
                        wcsstr(args, L"quick") ? 2
                        : wcsstr(args, L"alt") ? 1
                                               : 0,
                        0);
        return 0;
    }
    TraceLoggingRegister(provider);
    WNDCLASS wc{};
    wc.hInstance = inst;
    wc.lpfnWndProc = proc;
    wc.lpszClassName = engine;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClass(&wc);
    host = overview.w = CreateWindowEx(
        (demo ? WS_EX_APPWINDOW : WS_EX_TOOLWINDOW) | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST, engine,
        L"TaskViewX", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    if (!host)
        return 1;

    overview.shell.connect();
    try {
        overview.warm();
    } catch (...) {
        return 3;
    }
    auto minimizeEvents = SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZESTART, nullptr,
                                          changes, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    auto fg = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, changes, 0, 0,
                              WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    auto objects = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE, nullptr, changes, 0, 0,
                                   WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    std::thread thread, receiver;
    if (!demo || trial) {
        thread = std::thread(hookThread);
        while (!ready)
            Sleep(1);
        if (!enabled) {
            thread.join();
            MessageBox(nullptr, L"无法启用快捷键。", L"TaskViewX", MB_ICONERROR);
            return 2;
        }
    }
    if (!demo || trial) {
        receiver = std::thread(padThread);
        while (!padReady)
            Sleep(1);
    }
    HANDLE stopWatch = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    std::thread watcher;
    if (!demo && !testing) {
        shellWake = CreateEvent(nullptr, FALSE, FALSE, nullptr);
        dockWake = CreateEvent(nullptr, FALSE, FALSE, nullptr);
        buttonOwner = host;
        if (stopWatch)
            watcher = std::thread(watchButtons, stopWatch);
        tray.hWnd = host;
        tray.uID = 1;
        tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        tray.uCallbackMessage = TRAY;
        tray.hIcon = LoadIcon(inst, MAKEINTRESOURCE(101));
        StringCchCopy(tray.szTip, 128, L"TaskViewX · 设置 / 恢复 Windows");
        Shell_NotifyIcon(NIM_ADD, &tray);
        Lease{}.restore();
        PostMessage(host, CONFIG, 0, 0);
        SetTimer(host, 43, 2000, nullptr);
    } else {
        if (trial) {
            if (!beginTouch())
                PostQuitMessage(4);
            SetTimer(host, 82, 65000, nullptr);
        } else if (testing) {
            SetTimer(host, 83, 180, nullptr);
            SetTimer(host, 80, 700, nullptr);
        } else
            PostMessage(host,
                        wcsstr(args, L"quick") ? REFRESH
                        : wcsstr(args, L"alt") ? ALT
                                               : WIN,
                        wcsstr(args, L"quick") ? 2 : 0, 0);
        if (trial) {
        } else if (wcsstr(args, L"--bench")) {
            SetTimer(host, 84, 640, nullptr);
            SetTimer(host, 82, 13000, nullptr);
        } else {
            SetTimer(host, 81, testing ? 1700 : 5200, nullptr);
            SetTimer(host, 82, testing ? 2250 : 5800, nullptr);
        }
    }
    MSG msg{};
    auto nextFrame = Clock::now();
    while (true) {
        if (overview.queued &&
            (Clock::now() >= nextFrame || !PeekMessage(&msg, nullptr, 0, 0, PM_NOREMOVE))) {
            SendMessage(host, FRAME, 0, 0);
            // Bound queue starvation without blocking XAML or input between presents.
            nextFrame = Clock::now() + std::chrono::milliseconds(3);
            continue;
        }
        if (GetMessage(&msg, nullptr, 0, 0) <= 0)
            break;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    if (thread.joinable()) {
        enabled = false;
        PostThreadMessage(GetThreadId(thread.native_handle()), WM_QUIT, 0, 0);
        thread.join();
    }
    minimizeMotion.reset();
    genie::shutdown();
    if (minimizeEvents)
        UnhookWinEvent(minimizeEvents);
    UnhookWinEvent(fg);
    UnhookWinEvent(objects);
    stopTouch();
    if (receiver.joinable()) {
        PostThreadMessage(GetThreadId(receiver.native_handle()), WM_QUIT, 0, 0);
        receiver.join();
    }
    taskButtons.close();
    if (watcher.joinable()) {
        SetEvent(stopWatch);
        watcher.join();
    }
    if (stopWatch)
        CloseHandle(stopWatch);
    if (dockWake)
        CloseHandle(dockWake);
    if (shellWake)
        CloseHandle(shellWake);
    Shell_NotifyIcon(NIM_DELETE, &tray);
    if (testing || demo) {
        FILE *f{};
        if (!_wfopen_s(&f, (folder() + L"\\last-test.txt").c_str(), L"w")) {
            fprintf(f,
                    "exit=%zu alt=%d win=%d thumbnails=%d frame_calls=%d last_dispatch_to_submit_ms=%.3f\n",
                    size_t(msg.wParam), altCount.load(), winCount.load(), valid, frames, firstMs);
            fprintf(f, "raw=%u three=%u four=%u vertical=%d horizontal=%d desktop=%d\n", pad.reports,
                    pad.three, pad.four, axes[1], axes[3], axes[4]);
            fprintf(f, "native_candidate_events=%d\n", nativeEvents);
            for (auto list : {&samples, &touchSamples}) {
                fprintf(f, "%s_ms", list == &samples ? "dispatch" : "touch_callback");
                for (double d : *list)
                    fprintf(f, " %.3f", d);
                fprintf(f, "\n");
            }
            fclose(f);
        }
    }
    overview.items.clear();
    overview.mini.clear();
    overview.focus.reset();
    overview.gpu = {};
    DestroyWindow(host);
    TraceLoggingUnregister(provider);
    return int(msg.wParam);
}
