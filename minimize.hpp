#pragma once
#include "minimize_pose.hpp"
#include <thread>
#include "genie.hpp"
// Only defer verified foreground controls. Client-drawn buttons keep native input.
constexpr UINT finishCaptionPress = WM_APP + 158, beginCaptionPress = WM_APP + 161;
struct CaptionPress {
    HWND window{};
    DWORD pid{}, tid{};
    RECT frame{}, button{};
    bool hit(POINT pt) const {
        RECT now{};
        DWORD owner{};
        return window && GetForegroundWindow() == window && GetWindowThreadProcessId(window, &owner) == tid &&
               owner == pid && GetWindowRect(window, &now) && EqualRect(&frame, &now) &&
               PtInRect(&button, pt) && GetAncestor(WindowFromPoint(pt), GA_ROOT) == window;
    }
    bool identify(HWND h, POINT pt) {
        if (!h || !GetWindowRect(h, &frame) || !PtInRect(&frame, pt))
            return false;
        int dpi = GetDpiForWindow(h);
        if (!dpi || pt.y - frame.top > MulDiv(64, dpi, 96) || frame.right - pt.x > MulDiv(210, dpi, 96) ||
            !(GetWindowLong(h, GWL_STYLE) & WS_MINIMIZEBOX) ||
            GetAncestor(WindowFromPoint(pt), GA_ROOT) != h || IsHungAppWindow(h))
            return false;
        tid = GetWindowThreadProcessId(h, &pid);
        if (!tid || pid == GetCurrentProcessId())
            return false;
        // Only verified caption controls. Custom client-area buttons keep native input.
        TITLEBARINFOEX title{sizeof title};
        constexpr auto flags = SMTO_BLOCK | SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT;
        DWORD_PTR result{};
        if (!SendMessageTimeout(h, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&title), flags, 5,
                                &result))
            return false;
        button = title.rgrect[2];
        if (result && !IsRectEmpty(&button)) {
            if ((title.rgstate[2] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE)) ||
                !PtInRect(&button, pt))
                return false;
        } else {
            if (!SendMessageTimeout(h, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y), flags, 5, &result) ||
                result != HTMINBUTTON)
                return false;
            int tolerance = MulDiv(8, dpi, 96);
            button = {pt.x - tolerance, pt.y - tolerance, pt.x + tolerance + 1, pt.y + tolerance + 1};
        }
        window = h;
        return true;
    }
};
inline std::atomic<bool> genieClicks{};
constexpr UINT minimizePress = WM_APP + 151;
constexpr UINT_PTR minimizeTimer = 152;
struct MinimizeMotion {
    HWND owner{}, source{}, overlay{};
    DWORD pid{}, tid{};
    HTHUMBNAIL thumb{};
    SIZE native{};
    bool curved{}, primed{}, placeholder{}, trayPress{};
    HWND initialFocus{};
    ULONGLONG pendingMinimize{};
    unsigned captures{}, misses{}, reused{};
    bool fresh{}, awaitCaptionUp{};
    void commitMinimize(HWND window) {
        awaitCaptionUp = false;
        if (!window || GetForegroundWindow() != window || IsIconic(window))
            return;
        if (source == window && armed && !playing && sameWindow() && curved) {
            pendingMinimize = GetTickCount64() + 110;
            tick();
        } else
            PostMessage(window, WM_SYSCOMMAND, SC_MINIMIZE, 0);
    }
    bool horizontal{}, reverse{};
    unsigned lastBandCount{};
    RECT bounds{};
    POINT anchor{}, origin{};
    ULONGLONG deadline{}, released{}, waitUntil{};
    Clock::time_point start{};
    bool armed{}, playing{}, expanding{}, handing{}, mapped{};
    unsigned expansions{}, maxGap{}, lastMs{}, lastX{}, lastY{};
    float elapsed{};
    Clock::time_point previous{};
    HANDLE clockStop{};
    std::thread pacing;
    std::atomic<bool> posted{};
    void stopClock() {
        if (clockStop) {
            SetEvent(clockStop);
            if (pacing.joinable())
                pacing.join();
            CloseHandle(clockStop);
            clockStop = nullptr;
        }
        posted = false;
    }
    ~MinimizeMotion() { stopClock(); }
    void pace() {
        using Wait = DWORD(WINAPI *)(UINT, const HANDLE *, DWORD);
        static auto wait = reinterpret_cast<Wait>(
            GetProcAddress(GetModuleHandle(L"dcomp.dll"), "DCompositionWaitForCompositorClock"));
        if (!wait || !(clockStop = CreateEvent(nullptr, TRUE, FALSE, nullptr)))
            return;
        try {
            pacing = std::thread([this, h = owner, stop = clockStop] {
                while (WaitForSingleObject(stop, 0) == WAIT_TIMEOUT) {
                    DWORD r = wait(1, &stop, 55);
                    if (r == WAIT_OBJECT_0)
                        break;
                    if (r != WAIT_OBJECT_0 + 1 && WaitForSingleObject(stop, 10) != WAIT_TIMEOUT)
                        break;
                    if (!posted.exchange(true) && !PostMessage(h, WM_TIMER, minimizeTimer, 0))
                        posted = false;
                }
            });
            SetTimer(owner, minimizeTimer, 80, nullptr);
        } catch (...) {
            stopClock();
        }
    }
    int style{}, duration{};
    unsigned starts{}, completed{}, frames{}, matches{};
    bool sameWindow() const {
        DWORD current{};
        return source && GetWindowThreadProcessId(source, &current) == tid && current == pid;
    }
    void restore() {
        if (armed && sameWindow()) {
            BOOL off = FALSE;
            DwmSetWindowAttribute(source, DWMWA_TRANSITIONS_FORCEDISABLED, &off, sizeof off);
        }
        armed = false;
    }
    void reset() {
        stopClock();
        if (pendingMinimize && sameWindow() && GetForegroundWindow() == source && !IsIconic(source))
            PostMessage(source, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        pendingMinimize = 0;
        if (expanding && !handing && sameWindow() && IsIconic(source))
            ShowWindowAsync(source, SW_RESTORE);

        restore();
        if (owner)
            KillTimer(owner, minimizeTimer);
        if (curved) {
            genie::clear(fresh && !expanding && sameWindow() && IsIconic(source));
            curved = false;
        }
        if (thumb)
            DwmUnregisterThumbnail(thumb);
        if (overlay)
            DestroyWindow(overlay);
        placeholder = primed = expanding = handing = false;
        owner = source = overlay = nullptr;
        thumb = nullptr;
        playing = false;
        released = 0;
    }
    static LRESULT CALLBACK layer(HWND w, UINT m, WPARAM a, LPARAM b) {
        if (m == WM_NCHITTEST)
            return HTTRANSPARENT;
        if (m == WM_MOUSEACTIVATE)
            return MA_NOACTIVATE;
        return DefWindowProc(w, m, a, b);
    }
    void prepare(HWND hostWindow, POINT pt) {
        auto fg = GetForegroundWindow();
        DockTarget button{};
        RECT active{};
        if (fg && dockLookup(fg, pt, button) && button.single && PtInRect(&button.button, pt) &&
            GetAncestor(WindowFromPoint(pt), GA_ROOT) == button.tray && !IsIconic(fg) &&
            !IsHungAppWindow(fg) && GetWindowRect(fg, &active)) {
            if (dockFlyout(button))
                return;
            ++matches;
            begin(hostWindow, fg, active, button, false, true);
            return;
        }
        HWND h = GetAncestor(WindowFromPoint(pt), GA_ROOT);
        RECT r{};
        if (!h || IsIconic(h) || !(GetWindowLong(h, GWL_STYLE) & WS_MINIMIZEBOX) || !GetWindowRect(h, &r) ||
            !PtInRect(&r, pt) || pt.y - r.top > MulDiv(88, GetDpiForWindow(h), 96))
            return;
        // A cross-process WM_NCHITTEST can disagree with DWM at mixed scaling.
        TITLEBARINFOEX title{sizeof title};
        DWORD_PTR result{};
        if (IsHungAppWindow(h))
            return;
        constexpr auto flags = SMTO_BLOCK | SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT;
        if (!SendMessageTimeout(h, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&title), flags, 14,
                                &result))
            return;
        if (result && !IsRectEmpty(&title.rgrect[2]) &&
            !(title.rgstate[2] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE))) {
            if (!PtInRect(&title.rgrect[2], pt))
                return;
        } else {
            // Extended WinUI title bars can expose HTMINBUTTON but no native rectangle.
            DWORD_PTR hit{};
            if (!SendMessageTimeout(h, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y), flags, 10, &hit))
                return;
            if (hit != HTMINBUTTON) {
                // Chromium draws its own 46 DIP caption controls. Do not consume
                // client clicks, and only play after the actual window is iconic.
                wchar_t cls[64]{};
                GetClassName(h, cls, 64);
                if (hit != HTCLIENT || wcscmp(cls, L"Chrome_WidgetWin_1") != 0 ||
                    !(GetWindowLong(h, GWL_STYLE) & WS_MAXIMIZEBOX))
                    return;
                RECT frame{};
                if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof frame)))
                    return;
                int dpi = GetDpiForWindow(h);
                if (!dpi)
                    return;
                auto x = MulDiv(frame.right - pt.x, 96, dpi), y = MulDiv(pt.y - frame.top, 96, dpi);
                if (x < 93 || x > 137 || y < 0 || y > 36)
                    return;
            }
        }
        ++matches;
        DockTarget dock{};
        dockLookup(h, {}, dock);
        begin(hostWindow, h, r, dock, false);
    }
    struct SavedFrame {
        HWND window;
        DWORD pid, tid;
        RECT rect, work, normal;
    };
    std::vector<SavedFrame> saved;
    void remember() {
        WINDOWPLACEMENT placement{sizeof placement};
        MONITORINFO mi{sizeof mi};
        if (!GetWindowPlacement(source, &placement) ||
            !GetMonitorInfo(MonitorFromWindow(source, MONITOR_DEFAULTTONEAREST), &mi))
            return;
        std::erase_if(saved, [&](auto &entry) { return entry.window == source || !IsWindow(entry.window); });
        RECT r = bounds;
        OffsetRect(&r, origin.x, origin.y);
        saved.push_back({source, pid, tid, r, mi.rcWork, placement.rcNormalPosition});
    }
    bool expand(HWND hostWindow, const DockTarget &target) {
        HWND h = target.window;
        WINDOWPLACEMENT placement{sizeof placement};
        if (!target.valid() || !IsIconic(h) || IsHungAppWindow(h) || !GetWindowPlacement(h, &placement))
            return false;
        RECT r = placement.rcNormalPosition;
        MONITORINFO mi{sizeof mi};
        if (!GetMonitorInfo(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi))
            return false;
        OffsetRect(&r, mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top);
        if (placement.flags & WPF_RESTORETOMAXIMIZED)
            r = mi.rcWork;
        for (auto &old : saved)
            if (old.window == h && old.pid == target.pid && old.tid == target.tid &&
                EqualRect(&mi.rcWork, &old.work) && EqualRect(&placement.rcNormalPosition, &old.normal))
                r = old.rect;
        if (IsRectEmpty(&r))
            return false;
        return begin(hostWindow, h, r, target, true);
    }
    bool begin(HWND hostWindow, HWND h, RECT r, const DockTarget &dock, bool open, bool fromTray = false,
               bool deferredCaption = false) {
        BOOL effects = TRUE;
        ANIMATIONINFO animation{sizeof animation};
        if (!SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &effects, 0) || !effects ||
            !SystemParametersInfo(SPI_GETANIMATION, sizeof animation, &animation, 0) ||
            !animation.iMinAnimate)
            return false;
        BOOL disabled = FALSE;
        if (SUCCEEDED(
                DwmGetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &disabled, sizeof disabled)) &&
            disabled)
            return false;
        MONITORINFO mi{sizeof mi};
        if (!GetMonitorInfo(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi))
            return false;
        reset();
        // The WinUI caption checks the hit window again on release. A visible
        // cross-process overlay can cancel that click even with HTTRANSPARENT.
        fresh = false;
        awaitCaptionUp = deferredCaption;
        trayPress = fromTray;
        auto m = mi.rcMonitor, work = mi.rcWork;
        OffsetRect(&r, -m.left, -m.top);
        bounds = r;
        anchor = {(work.right + work.left) / 2 - m.left, work.bottom - m.top};
        if (work.top > m.top)
            anchor.y = work.top - m.top;
        if (work.left > m.left || work.right < m.right) {
            anchor.x = (work.left > m.left ? work.left : work.right) - m.left;
            anchor.y = (work.top + work.bottom) / 2 - m.top;
        }
        horizontal = work.left > m.left || work.right < m.right;
        reverse = horizontal ? work.left > m.left : work.top > m.top;
        mapped = dock.window == h;
        if (mapped) {
            auto center = dock.center();
            if (PtInRect(&m, center)) {
                anchor = {center.x - m.left, center.y - m.top};
                horizontal = dock.bar.right - dock.bar.left < dock.bar.bottom - dock.bar.top;
                reverse = horizontal ? anchor.x < (m.right - m.left) / 2 : anchor.y < (m.bottom - m.top) / 2;
            } else
                mapped = false;
        }
        lastX = anchor.x + m.left;
        lastY = anchor.y + m.top;
        // Never present a full-monitor topmost surface over Explorer. The anchor
        // stays at the real button, outside our client area, so the motion clips behind it.
        RECT client = work, shared{};
        if (mapped && IntersectRect(&shared, &client, &dock.bar)) {
            if (horizontal) {
                if (reverse)
                    client.left = shared.right;
                else
                    client.right = shared.left;
            } else {
                if (reverse)
                    client.top = shared.bottom;
                else
                    client.bottom = shared.top;
            }
        }
        if (EqualRect(&client, &m))
            --client.bottom;
        if (IsRectEmpty(&client))
            return false;
        origin = {client.left, client.top};
        OffsetRect(&bounds, m.left - client.left, m.top - client.top);
        anchor.x += m.left - client.left;
        anchor.y += m.top - client.top;
        WNDCLASS cls{};
        cls.hInstance = GetModuleHandle(nullptr);
        cls.lpfnWndProc = layer;
        cls.lpszClassName = L"TaskViewX.MinimizeMotion";
        if (!RegisterClass(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return false;
        overlay = CreateWindowEx(
            WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            cls.lpszClassName, L"", WS_POPUP, client.left, client.top, client.right - client.left,
            client.bottom - client.top, nullptr, nullptr, cls.hInstance, nullptr);
        owner = hostWindow;
        source = h;
        tid = GetWindowThreadProcessId(h, &pid);
        SIZE size{};
        BOOL on = TRUE;
        if (!overlay || !tid || FAILED(DwmRegisterThumbnail(overlay, h, &thumb)) ||
            FAILED(DwmQueryThumbnailSourceSize(thumb, &size)) || size.cx < 1 || size.cy < 1 ||
            !SetTimer(owner, minimizeTimer, 10, nullptr) ||
            (!open && !trayPress && !deferredCaption && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) ||
            !sameWindow() || !!IsIconic(h) != open ||
            FAILED(DwmSetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &on, sizeof on))) {
            reset();
            return false;
        }
        style = option(L"General", L"MinimizeStyle", 0, 0, 3);
        native = size;
        if (trayPress && style == 3 && !horizontal && !reverse && GetForegroundWindow() == source) {
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION;
            RECT frame{};
            if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof frame))) {
                OffsetRect(&frame, -origin.x, -origin.y);
                p.rcDestination = frame;
            } else
                p.rcDestination = bounds;
            p.fVisible = TRUE;
            if (SUCCEEDED(DwmUpdateThumbnailProperties(thumb, &p))) {
                placeholder = SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0,
                                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            }
        }
        if (style == 3) {
            curved = !horizontal && !reverse && genie::prepare(h, overlay, bounds, origin, open);
            if (!curved)
                style = 0;
            else if (!open && genie::ready()) {
                fresh = true;
                ++captures;
            }
        }
        duration = option(L"General", L"MinimizeMs", 320, 120, 750);
        lastBandCount = 0;
        armed = true;
        deadline = GetTickCount64() + 1500;
        waitUntil = 0;
        initialFocus = GetForegroundWindow();
        expanding = open;
        if (open) {
            ++expansions;
            tick();
        }
        return true;
    }
    void tick() {
        posted = false;
        if (!sameWindow()) {
            reset();
            return;
        }
        if (handing) {
            if (GetTickCount64() >= deadline || (!IsIconic(source) && GetTickCount64() >= released)) {
                ++completed;
                reset();
            }
            return;
        }
        if (curved && !playing) {
            bool got = genie::ready();
            if (got && !fresh && !expanding) {
                fresh = true;
                ++captures;
            }
            if (pendingMinimize) {
                if (GetForegroundWindow() != source || IsIconic(source)) {
                    pendingMinimize = 0;
                    reset();
                    return;
                }
                if (!got && GetTickCount64() < pendingMinimize)
                    return;
                pendingMinimize = 0;
                released = GetTickCount64();
                if (!PostMessage(source, WM_SYSCOMMAND, SC_MINIMIZE, 0)) {
                    reset();
                    return;
                }
            }
            if (got) {
                // Ensure the image is already present before Explorer hides the source.
                if (trayPress && !primed && !IsIconic(source) && GetForegroundWindow() == source &&
                    genie::draw(0, anchor, 24.f * GetDpiForWindow(overlay) / 96.f)) {
                    primed = SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0,
                                          SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                }
            } else if (IsIconic(source)) {
                // Keep the full DWM image in place during a cold first capture.
                if (placeholder && !expanding) {
                    auto now = GetTickCount64();
                    if (!waitUntil)
                        waitUntil = now + 40;
                    if (now < waitUntil)
                        return;
                }
                ++misses;
                if (genie::reuse())
                    ++reused;
                else {
                    genie::clear(false);
                    curved = false;
                    style = 0;
                }
            }
        }
        const HWND foreground = GetForegroundWindow();
        if (expanding && foreground && foreground != initialFocus && foreground != source) {
            expanding = false;
            reset();
            return;
        }
        if (!IsIconic(source)) {
            auto now = GetTickCount64();
            if (!awaitCaptionUp && !released && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000))
                released = now;
            if (playing || now >= deadline || (released && now - released > 250))
                reset();
            return;
        }
        if (!playing) {
            if (!expanding) {
                restore();
                if (fresh) {
                    genie::remember();
                    fresh = false;
                }
                remember();
            }
            playing = true;
            ++starts;
            frames = 0;
            maxGap = 0;
            elapsed = 0;
            pace();
            start = previous = Clock::now();
        }
        auto now = Clock::now();
        float dt = std::chrono::duration<float, std::milli>(now - previous).count();
        if (frames && dt < 3)
            return;
        previous = now;
        maxGap = std::max(maxGap, unsigned(dt + .5f));
        elapsed += std::min(dt, 28.f);
        lastMs = unsigned(std::chrono::duration<float, std::milli>(now - start).count());
        float t = std::min(1.f, elapsed / duration);
        if (t >= 1 && !expanding) {
            ++completed;
            reset();
            return;
        }
        if (expanding)
            t = 1 - t;
        if (style == 3) {
            lastBandCount = 0;
            if (!genie::draw(t, anchor, 24.f * GetDpiForWindow(overlay) / 96.f)) {
                reset();
                return;
            }
        } else {
            lastBandCount = 1;
            auto pose = minimizePose(style, t);
            float scale = pose.scale;
            float x = std::lerp((bounds.left + bounds.right) * .5f, float(anchor.x), pose.x);
            float y = std::lerp((bounds.top + bounds.bottom) * .5f, float(anchor.y), pose.y);
            if (style == 0) {
                // A centred source needs a visible arc even directly above the destination.
                float dx = float(anchor.x) - (bounds.left + bounds.right) * .5f;
                float dy = float(anchor.y) - (bounds.top + bounds.bottom) * .5f;
                float bend = 16 * t * t * (1 - t) * (1 - t);
                if (std::abs(dx) < std::abs(dy) * .25f)
                    x += dy * .11f * bend;
            }
            float w = (bounds.right - bounds.left) * .5f * scale,
                  h = (bounds.bottom - bounds.top) * .5f * scale;
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
            p.rcDestination = {LONG(x - w), LONG(y - h), LONG(x + w), LONG(y + h)};
            p.opacity = BYTE(255 * pose.opacity);
            p.fVisible = TRUE;
            if (FAILED(DwmUpdateThumbnailProperties(thumb, &p))) {
                reset();
                return;
            }
        }
        if (placeholder && curved) {
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_VISIBLE;
            DwmUpdateThumbnailProperties(thumb, &p);
            placeholder = false;
        }
        if (!frames && !primed)
            SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ++frames;
        if (expanding && t <= 0) {
            handing = true;
            released = GetTickCount64() + 32;
            deadline = released + 220;
            ShowWindowAsync(source, SW_RESTORE);
            SetForegroundWindow(source);
        }
    }
};
