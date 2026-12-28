#pragma once
// The mouse hook only posts coordinates. Never swallow the native click or
// synchronously call foreign applications from the input pump.
constexpr UINT minimizePress = WM_APP + 151;
constexpr UINT_PTR minimizeTimer = 152;
struct MinimizeMotion {
    HWND owner{}, source{}, overlay{};
    DWORD pid{}, tid{};
    HTHUMBNAIL thumb{};
    RECT bounds{};
    POINT anchor{};
    ULONGLONG deadline{}, released{};
    Clock::time_point start{};
    bool armed{}, playing{};
    unsigned starts{}, completed{}, frames{};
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
        restore();
        if (owner)
            KillTimer(owner, minimizeTimer);
        if (thumb)
            DwmUnregisterThumbnail(thumb);
        if (overlay)
            DestroyWindow(overlay);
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
        HWND h = GetAncestor(WindowFromPoint(pt), GA_ROOT);
        RECT r{};
        if (!h || IsIconic(h) || !(GetWindowLong(h, GWL_STYLE) & WS_MINIMIZEBOX) || !GetWindowRect(h, &r) ||
            !PtInRect(&r, pt) || pt.y - r.top > MulDiv(88, GetDpiForWindow(h), 96))
            return;
        // A cross-process WM_NCHITTEST can disagree with DWM at mixed scaling.
        TITLEBARINFOEX title{sizeof title};
        DWORD_PTR result{};
        if (!SendMessageTimeout(h, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&title),
                                SMTO_BLOCK | SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 14, &result) ||
            !result || (title.rgstate[2] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE)) ||
            !PtInRect(&title.rgrect[2], pt))
            return;
        BOOL effects = TRUE;
        ANIMATIONINFO animation{sizeof animation};
        if (!SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &effects, 0) || !effects ||
            !SystemParametersInfo(SPI_GETANIMATION, sizeof animation, &animation, 0) ||
            !animation.iMinAnimate)
            return;
        BOOL disabled = FALSE;
        if (SUCCEEDED(
                DwmGetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &disabled, sizeof disabled)) &&
            disabled)
            return;
        MONITORINFO mi{sizeof mi};
        if (!GetMonitorInfo(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi))
            return;
        reset();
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
        WNDCLASS cls{};
        cls.hInstance = GetModuleHandle(nullptr);
        cls.lpfnWndProc = layer;
        cls.lpszClassName = L"TaskViewX.MinimizeMotion";
        if (!RegisterClass(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return;
        overlay = CreateWindowEx(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                                     WS_EX_TOOLWINDOW,
                                 cls.lpszClassName, L"", WS_POPUP, m.left, m.top, m.right - m.left,
                                 m.bottom - m.top, nullptr, nullptr, cls.hInstance, nullptr);
        owner = hostWindow;
        source = h;
        tid = GetWindowThreadProcessId(h, &pid);
        SIZE size{};
        BOOL on = TRUE;
        if (!overlay || !tid || FAILED(DwmRegisterThumbnail(overlay, h, &thumb)) ||
            FAILED(DwmQueryThumbnailSourceSize(thumb, &size)) || size.cx < 1 || size.cy < 1 ||
            !SetTimer(owner, minimizeTimer, 10, nullptr) || !(GetAsyncKeyState(VK_LBUTTON) & 0x8000) ||
            !sameWindow() || IsIconic(h) ||
            FAILED(DwmSetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &on, sizeof on))) {
            reset();
            return;
        }
        armed = true;
        deadline = GetTickCount64() + 1500;
    }
    void tick() {
        if (!sameWindow()) {
            reset();
            return;
        }
        if (!IsIconic(source)) {
            auto now = GetTickCount64();
            if (!released && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000))
                released = now;
            if (playing || now >= deadline || (released && now - released > 80))
                reset();
            return;
        }
        if (!playing) {
            restore();
            playing = true;
            start = Clock::now();
            ++starts;
            frames = 0;
        }
        float t = std::chrono::duration<float>(Clock::now() - start).count() / .235f;
        if (t >= 1) {
            ++completed;
            reset();
            return;
        }
        float u = t * t * (3 - 2 * t);
        float scale = 1 - .957f * u;
        float x = std::lerp((bounds.left + bounds.right) * .5f, float(anchor.x), 1 - std::pow(1 - t, 2.f));
        float y = std::lerp((bounds.top + bounds.bottom) * .5f, float(anchor.y), u);
        float w = (bounds.right - bounds.left) * .5f * scale, h = (bounds.bottom - bounds.top) * .5f * scale;
        DWM_THUMBNAIL_PROPERTIES p{};
        p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
        p.rcDestination = {LONG(x - w), LONG(y - h), LONG(x + w), LONG(y + h)};
        p.opacity = BYTE(255 * std::min(1.f, (1 - t) * 3.5f));
        p.fVisible = TRUE;
        if (FAILED(DwmUpdateThumbnailProperties(thumb, &p))) {
            reset();
            return;
        }
        if (!frames)
            SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ++frames;
    }
};
