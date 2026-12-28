// The DWM thumbnail tree is composited above the destination HWND's client content.
// A separate owned, hit-transparent visual keeps the moving outline in front of it.
float overviewEase(void *, float, bool) noexcept;
bool overviewLabels(void *) noexcept;
bool xamlClose(void *, float, float, float) noexcept;
bool xamlCaption(void *, LPCWSTR, float, float, float, UINT, float) noexcept;
HRESULT openMotion(HWND, void **) noexcept;
void endMotion(void *) noexcept;
void resetMotion(void *) noexcept;
void placeMotion(void *, float, float, float, float, float, UINT, float, int, int, float);
#include <commctrl.h>
#pragma comment(lib, "comctl32.lib")
struct FocusLayer {
    // XAML's DesktopChildSiteBridge performs its own native hit test before
    // its transparent owner. Only the underlying overview should take input.
    static LRESULT CALLBACK passThrough(HWND h, UINT m, WPARAM a, LPARAM b, UINT_PTR id, DWORD_PTR) {
        if (m == WM_NCHITTEST)
            return HTTRANSPARENT;
        if (m == WM_MOUSEACTIVATE)
            return MA_NOACTIVATE;
        if (m == WM_NCDESTROY)
            RemoveWindowSubclass(h, passThrough, id);
        return DefSubclassProc(h, m, a, b);
    }
    void *motion{};
    HRESULT motionStatus = E_PENDING;
    HWND window{};
    com_ptr<IDCompositionTarget> target;
    com_ptr<IDCompositionVisual> visual;
    com_ptr<IDCompositionSurface> surface;
    com_ptr<IDCompositionEffectGroup> opacity;
    com_ptr<ID2D1DeviceContext> draw;
    com_ptr<ID2D1SolidColorBrush> stroke;
    float width{}, height{}, dpi{};
    UINT color{};
    IDCompositionDevice *bound{};
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM a, LPARAM b) {
        if (m == WM_NCHITTEST)
            return HTTRANSPARENT;
        if (m == WM_MOUSEACTIVATE)
            return MA_NOACTIVATE;
        return DefWindowProc(h, m, a, b);
    }
    void init(HWND owner, GPU &g) {
        using winrt::check_hresult;
        auto inst = GetModuleHandle(nullptr);
        WNDCLASS wc{};
        wc.hInstance = inst;
        wc.lpfnWndProc = proc;
        wc.lpszClassName = L"TaskViewX.FocusLayer";
        RegisterClass(&wc);
        window = CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP |
                                    WS_EX_TRANSPARENT | WS_EX_TOPMOST,
                                wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, owner, nullptr, inst, nullptr);
        if (!window)
            winrt::throw_last_error();
        SetWindowPos(window, HWND_TOPMOST, 0, 0, g.width, g.height, SWP_NOMOVE | SWP_NOACTIVATE);
        motionStatus = openMotion(window, &motion);
        if (motion) {
            HWND bridge = GetWindow(window, GW_CHILD);
            if (!bridge || !SetWindowSubclass(bridge, passThrough, 1, 0)) {
                endMotion(motion);
                motion = nullptr;
                motionStatus = E_FAIL;
            }
        }
        if (motion) {
            bound = g.dc.get();
            return;
        }
        check_hresult(g.dc->CreateTargetForHwnd(window, TRUE, target.put()));
        check_hresult(g.dc->CreateVisual(visual.put()));
        check_hresult(g.dc->CreateEffectGroup(opacity.put()));
        check_hresult(visual->SetEffect(opacity.get()));
        check_hresult(target->SetRoot(visual.get()));
        com_ptr<ID2D1Device> device;
        g.ctx->GetDevice(device.put());
        check_hresult(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, draw.put()));
        check_hresult(draw->CreateSolidColorBrush(ColorF(0u), stroke.put()));
        bound = g.dc.get();
    }
    void conceal() {
        resetMotion(motion);
        if (window && IsWindowVisible(window))
            ShowWindow(window, SW_HIDE);
    }
    void reset() {
        endMotion(motion);
        motion = nullptr;
        if (window && IsWindow(window))
            DestroyWindow(window);
        *this = {};
    }
    void place(HWND owner, GPU &g, Box b, float k, UINT accent, float alpha, int ms = 0, int fade = 0, float radius = -1) {
        using winrt::check_hresult;
        if (bound != g.dc.get()) {
            reset();
            init(owner, g);
        }
        if (!IsWindowVisible(window)) {
            RECT r{};
            GetWindowRect(owner, &r);
            SetWindowPos(window, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                         SWP_NOACTIVATE);
        }
        if (motion) {
            placeMotion(motion, b.x, b.y, b.w, b.h, k, accent, alpha, ms, fade, radius);
            return;
        }
        float pad = 4 * k;
        if (!surface || b.w != width || b.h != height || accent != color || k != dpi) {
            width = b.w;
            height = b.h;
            dpi = k;
            color = accent;
            surface = nullptr;
            check_hresult(g.dc->CreateSurface(UINT(ceilf(width + 2 * pad)), UINT(ceilf(height + 2 * pad)),
                                              DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED,
                                              surface.put()));
            POINT origin{};
            com_ptr<IDXGISurface> pixels;
            check_hresult(surface->BeginDraw(nullptr, IID_PPV_ARGS(pixels.put()), &origin));
            auto props =
                BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                  PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            com_ptr<ID2D1Bitmap1> bitmap;
            check_hresult(draw->CreateBitmapFromDxgiSurface(pixels.get(), &props, bitmap.put()));
            draw->SetTarget(bitmap.get());
            draw->BeginDraw();
            draw->Clear(ColorF(0u, 0.f));
            Box rect{pad + origin.x, pad + origin.y, width, height};
            auto path = RoundedRect(rect.rect(), 8 * k, 8 * k);
            stroke->SetColor(ColorF(0u, .24f));
            draw->DrawRoundedRectangle(path, stroke.get(), 4 * k);
            stroke->SetColor(ColorF(accent));
            draw->DrawRoundedRectangle(path, stroke.get(), 2.5f * k);
            auto hr = draw->EndDraw();
            draw->SetTarget(nullptr);
            check_hresult(surface->EndDraw());
            check_hresult(hr);
            check_hresult(visual->SetContent(surface.get()));
        }
        check_hresult(visual->SetOffsetX(b.x - pad));
        check_hresult(visual->SetOffsetY(b.y - pad));
        check_hresult(opacity->SetOpacity(alpha));
    }
    void reveal() {
        if (window && !IsWindowVisible(window))
            ShowWindow(window, SW_SHOWNOACTIVATE);
    }
};
