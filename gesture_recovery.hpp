#pragma once
// DWM's Ghost window can suppress background precision touchpad reports even
// while RIDEV_INPUTSINK remains registered. Only a user click changes focus.
struct GestureRecovery {
    static constexpr UINT refresh = WM_APP + 154;
    static constexpr wchar_t name[] = L"TaskViewX.GestureRecovery";
    HWND popup{}, ghost{}, dismissed{};
    bool english{};
    unsigned offers{}, activations{};
    static bool isGhost(HWND h) {
        wchar_t cls[32]{};
        return h && IsWindowVisible(h) && GetClassName(h, cls, 32) && !wcscmp(cls, L"Ghost") &&
               IsHungAppWindow(h);
    }
    static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
        if (m == WM_NCCREATE)
            SetWindowLongPtr(w, GWLP_USERDATA,
                             reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCT *>(b)->lpCreateParams));
        auto self = reinterpret_cast<GestureRecovery *>(GetWindowLongPtr(w, GWLP_USERDATA));
        if (!self)
            return DefWindowProc(w, m, a, b);
        if (m == WM_ACTIVATE) {
            if (LOWORD(a) != WA_INACTIVE)
                ++self->activations;
            InvalidateRect(w, nullptr, FALSE);
        }
        if (m == WM_CLOSE || (m == WM_KEYDOWN && a == VK_ESCAPE)) {
            self->dismissed = self->ghost;
            self->close();
            return 0;
        }
        if (m == WM_LBUTTONDOWN) {
            if (isGhost(self->ghost))
                SetForegroundWindow(w);
            return 0;
        }
        if (m == WM_PAINT) {
            PAINTSTRUCT paint{};
            auto dc = BeginPaint(w, &paint);
            RECT r{};
            GetClientRect(w, &r);
            bool active = GetForegroundWindow() == w;
            SetDCBrushColor(dc, active ? RGB(0, 94, 151) : RGB(34, 36, 42));
            FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
            auto font = CreateFont(-MulDiv(14, GetDpiForWindow(w), 96), 0, 0, 0, FW_MEDIUM, FALSE, FALSE,
                                   FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            auto previous = SelectObject(dc, font);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(255, 255, 255));
            auto text = self->english ? (active ? L"TaskViewX   ·   Swipe with three fingers   ·   Esc"
                                                : L"App unresponsive   ·   Click to resume gestures")
                                      : (active ? L"TaskViewX   ·   请三指上滑或横滑   ·   Esc 退出"
                                                : L"应用未响应   ·   点击恢复三指手势");
            DrawText(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(dc, previous);
            DeleteObject(font);
            EndPaint(w, &paint);
            return 0;
        }
        return DefWindowProc(w, m, a, b);
    }
    void close() {
        auto h = popup;
        popup = ghost = nullptr;
        if (h)
            DestroyWindow(h);
    }
    void update(bool busy) {
        auto fg = GetForegroundWindow();
        if (popup && (fg == popup || fg == ghost) && isGhost(ghost))
            return;
        close();
        if (!fg || fg == dismissed)
            return;
        dismissed = nullptr;
        if (busy || !isGhost(fg))
            return;
        auto inst = GetModuleHandle(nullptr);
        WNDCLASS wc{};
        wc.hInstance = inst;
        wc.lpfnWndProc = proc;
        wc.lpszClassName = name;
        wc.hCursor = LoadCursor(nullptr, IDC_HAND);
        if (!RegisterClass(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return;
        MONITORINFO info{sizeof info};
        if (!GetMonitorInfo(MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST), &info))
            return;
        auto r = info.rcWork;
        int dpi = GetDpiForWindow(fg);
        int width = std::min(int(r.right - r.left), MulDiv(364, dpi, 96));
        int height = MulDiv(44, dpi, 96);
        english = option(L"General", L"English", 0);
        ghost = fg;
        popup = CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, name, L"TaskViewX", WS_POPUP,
                               (r.left + r.right - width) / 2, r.top + height / 2, width, height, nullptr,
                               nullptr, inst, this);
        if (!popup || GetForegroundWindow() != fg) {
            close();
            return;
        }
        DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
        DwmSetWindowAttribute(popup, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof corner);
        ShowWindow(popup, SW_SHOWNOACTIVATE);
        ++offers;
    }
};
