#pragma once
#include "minimize_pose.hpp"
// The mouse hook only posts coordinates. Never swallow the native click or
// synchronously call foreign applications from the input pump.
constexpr UINT minimizePress = WM_APP + 151;
constexpr UINT_PTR minimizeTimer = 152;
struct MinimizeMotion {
    HWND owner{}, source{}, overlay{};
    DWORD pid{}, tid{};
    HTHUMBNAIL thumb{};
    SIZE native{};
    std::vector<HTHUMBNAIL> bands;
    bool horizontal{}, reverse{};
    unsigned lastBandCount{};
    RECT bounds{};
    POINT anchor{};
    ULONGLONG deadline{}, released{};
    Clock::time_point start{};
    bool armed{}, playing{};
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
        restore();
        if (owner)
            KillTimer(owner, minimizeTimer);
        for (auto band : bands)
            DwmUnregisterThumbnail(band);
        bands.clear();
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
        horizontal = work.left > m.left || work.right < m.right;
        reverse = horizontal ? work.left > m.left : work.top > m.top;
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
        style = option(L"General", L"MinimizeStyle", 0, 0, 3);
        native = size;
        if (style == 3) {
            int length = horizontal ? size.cx : size.cy;
            int count = std::min(length, std::clamp(length / 5, 96, 192));
            for (int i = 1; i < count; ++i) {
                HTHUMBNAIL band{};
                if (FAILED(DwmRegisterThumbnail(overlay, h, &band)))
                    break;
                bands.push_back(band);
            }
            if (bands.size() < 8)
                style = 0;
        }
        duration = option(L"General", L"MinimizeMs", 320, 120, 750);
        armed = true;
        deadline = GetTickCount64() + 1500;
    }
    bool drawFunnel(float time) {
        Funnel f(time);
        int count = int(bands.size()) + 1;
        lastBandCount = count;
        float nearEdge = float(horizontal ? bounds.right : bounds.bottom);
        float farEdge = float(horizontal ? bounds.left : bounds.top);
        if (reverse)
            std::swap(nearEdge, farEdge);
        float end = float(horizontal ? anchor.x : anchor.y);
        float lo = float(horizontal ? bounds.top : bounds.left),
              hi = float(horizontal ? bounds.bottom : bounds.right);
        float target = float(horizontal ? anchor.y : anchor.x);
        float throat = std::min(24.f * (GetDpiForWindow(overlay) / 96.f), (hi - lo) * .08f);
        int length = horizontal ? native.cx : native.cy;
        LONG prev = lround(f.edge(0, farEdge, nearEdge, end));
        for (int i = 0; i < count; ++i) {
            int j = reverse ? count - i - 1 : i;
            int a = MulDiv(j, length, count), b = MulDiv(j + 1, length, count);
            LONG next = lround(f.edge(float(i + 1) / count, farEdge, nearEdge, end));
            float pinch = f.pinch((i + .5f) / count);
            LONG left = lround(std::lerp(lo, target - throat, pinch));
            LONG right = lround(std::lerp(hi, target + throat, pinch));
            LONG top = std::min(prev, next), bottom = std::max(prev, next);
            prev = next;
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_VISIBLE;
            if (bottom > top && right > left && f.opacity > 0) {
                p.dwFlags |= DWM_TNP_RECTSOURCE | DWM_TNP_RECTDESTINATION | DWM_TNP_OPACITY;
                p.rcSource = horizontal ? RECT{a, 0, b, native.cy} : RECT{0, a, native.cx, b};
                p.rcDestination =
                    horizontal ? RECT{top, left, bottom, right} : RECT{left, top, right, bottom};
                p.fVisible = TRUE;
                p.opacity = BYTE(f.opacity * 255);
            }
            if (FAILED(DwmUpdateThumbnailProperties(i ? bands[i - 1] : thumb, &p)))
                return false;
        }
        return true;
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
        float t = std::chrono::duration<float, std::milli>(Clock::now() - start).count() / duration;
        if (t >= 1) {
            ++completed;
            reset();
            return;
        }
        if (style == 3) {
            if (!drawFunnel(t)) {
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
        if (!frames)
            SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ++frames;
    }
};
