#pragma once
#include "shell.hpp"
#include "config.hpp"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <cmath>
#include <array>
#include <wincodec.h>
#include <map>
using namespace D2D1;
struct Box {
    float x = 0, y = 0, w = 0, h = 0;
    bool has(float a, float b) const { return a >= x && a < x + w && b >= y && b < y + h; }
    D2D1_RECT_F rect(float pad = 0) const { return RectF(x - pad, y - pad, x + w + pad, y + h + pad); }
    RECT pixels() const { return {lround(x), lround(y), lround(x + w), lround(y + h)}; }
};
inline Box mix(Box a, Box b, float t) {
    return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t), std::lerp(a.w, b.w, t), std::lerp(a.h, b.h, t)};
}
struct GPU {
    com_ptr<ID3D11Device> dev;
    com_ptr<IDXGISwapChain1> swap;
    com_ptr<IDCompositionDevice> dc;
    com_ptr<IDCompositionTarget> dest;
    com_ptr<IDCompositionVisual> root;
    com_ptr<ID2D1DeviceContext> ctx;
    com_ptr<ID2D1SolidColorBrush> brush;
    com_ptr<IDWriteFactory> dw;
    com_ptr<IDWriteTextFormat> font;
    com_ptr<IDWriteTextLayout> dummy;
    UINT width = 0, height = 0;
    float dpi = 1;
    bool sleeping = false, reduced = false;
    void bind() {
        com_ptr<IDXGISurface> surface;
        winrt::check_hresult(swap->GetBuffer(0, IID_PPV_ARGS(surface.put())));
        auto prop = BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                      PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        com_ptr<ID2D1Bitmap1> bitmap;
        winrt::check_hresult(ctx->CreateBitmapFromDxgiSurface(surface.get(), &prop, bitmap.put()));
        ctx->SetTarget(bitmap.get());
    }
    void init(HWND w, UINT x, UINT y, float scale) {
        using winrt::check_hresult;
        dpi = scale;
        width = x;
        height = y;
        auto make = [&](D3D_DRIVER_TYPE type) {
            return D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                     D3D11_SDK_VERSION, dev.put(), nullptr, nullptr);
        };
        if (FAILED(make(D3D_DRIVER_TYPE_HARDWARE)))
            check_hresult(make(D3D_DRIVER_TYPE_WARP));
        auto dx = dev.as<IDXGIDevice>();
        com_ptr<IDXGIAdapter> adapter;
        com_ptr<IDXGIFactory2> factory;
        check_hresult(dx->GetAdapter(adapter.put()));
        check_hresult(adapter->GetParent(IID_PPV_ARGS(factory.put())));
        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Width = x;
        d.Height = y;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = 2;
        d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        check_hresult(factory->CreateSwapChainForComposition(dev.get(), &d, nullptr, swap.put()));
        dx.as<IDXGIDevice1>()->SetMaximumFrameLatency(1);
        check_hresult(DCompositionCreateDevice(dx.get(), IID_PPV_ARGS(dc.put())));
        check_hresult(dc->CreateTargetForHwnd(w, TRUE, dest.put()));
        check_hresult(dc->CreateVisual(root.put()));
        check_hresult(root->SetContent(swap.get()));
        check_hresult(dest->SetRoot(root.get()));
        com_ptr<ID2D1Device> device;
        check_hresult(D2D1CreateDevice(dx.get(), nullptr, device.put()));
        check_hresult(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, ctx.put()));
        bind();
        check_hresult(ctx->CreateSolidColorBrush(ColorF(0u), brush.put()));
        check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                          reinterpret_cast<IUnknown **>(dw.put())));
        check_hresult(dw->CreateTextFormat(L"Segoe UI Variable", nullptr, DWRITE_FONT_WEIGHT_MEDIUM,
                                           DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14 * dpi,
                                           L"zh-CN", font.put()));
        font->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        font->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER};
        com_ptr<IDWriteInlineObject> ellipsis;
        dw->CreateEllipsisTrimmingSign(font.get(), ellipsis.put());
        font->SetTrimming(&trim, ellipsis.get());
    }
    struct CachedPicture {
        com_ptr<ID2D1Bitmap> bitmap;
        uint64_t used;
        bool full;
    };
    uint64_t serial = 0;
    std::map<wstring, CachedPicture> images;
    ID2D1Bitmap *picture(const wstring &path, UINT limit) {
        if (path.size() < 3 || path[1] != L':' || path[2] != L'\\')
            return nullptr;
        wstring key = std::to_wstring(limit) + path;
        if (auto it = images.find(key); it != images.end()) {
            it->second.used = ++serial;
            return it->second.bitmap.get();
        }
        // Keep both sides of a slide alive independently of strip thumbnail churn.
        bool full = limit > 440;
        auto oldest = images.end();
        int count = 0;
        for (auto it = images.begin(); it != images.end(); ++it) {
            if (it->second.full != full)
                continue;
            ++count;
            if (oldest == images.end() || it->second.used < oldest->second.used)
                oldest = it;
        }
        if (count >= (full ? 2 : std::max(12, int(width / (180.f * dpi)) + 2)))
            images.erase(oldest);
        auto &entry = images[key];
        entry.used = ++serial;
        entry.full = full;
        com_ptr<IWICImagingFactory> f;
        com_ptr<IWICBitmapDecoder> decoder;
        com_ptr<IWICBitmapFrameDecode> frame;
        com_ptr<IWICBitmapScaler> scaler;
        com_ptr<IWICFormatConverter> fmt;
        UINT w = 0, h = 0;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(f.put()))) ||
            FAILED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnLoad, decoder.put())) ||
            FAILED(decoder->GetFrame(0, frame.put())) || FAILED(frame->GetSize(&w, &h)) || !w || !h ||
            w > 32768 || h > 32768)
            return nullptr;
        float scale = std::min(1.f, float(limit) / std::max(w, h));
        if (FAILED(f->CreateBitmapScaler(scaler.put())) ||
            FAILED(scaler->Initialize(frame.get(), std::max(1u, UINT(w * scale)),
                                      std::max(1u, UINT(h * scale)), WICBitmapInterpolationModeLinear)) ||
            FAILED(f->CreateFormatConverter(fmt.put())) ||
            FAILED(fmt->Initialize(scaler.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                   nullptr, 0, WICBitmapPaletteTypeCustom)))
            return nullptr;
        ctx->CreateBitmapFromWicBitmap(fmt.get(), nullptr, entry.bitmap.put());
        return entry.bitmap.get();
    }
    com_ptr<ID2D1Bitmap> appIcon(HWND window, LPCWSTR path) {
        DWORD_PTR handle = 0;
        bool responsive = !IsHungAppWindow(window);
        if (responsive)
            responsive = SendMessageTimeout(window, WM_GETICON, ICON_BIG, GetDpiForWindow(window),
                                            SMTO_ABORTIFHUNG | SMTO_BLOCK, 4, &handle) != 0;
        if (!handle)
            handle = GetClassLongPtr(window, GCLP_HICON);
        if (!handle && responsive)
            SendMessageTimeout(window, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 3, &handle);
        if (!handle)
            handle = GetClassLongPtr(window, GCLP_HICONSM);
        HICON owned{};
        if (!handle && responsive && path && *path && ExtractIconEx(path, 0, &owned, nullptr, 1) == 1)
            handle = (DWORD_PTR)owned;
        if (!handle)
            handle = (DWORD_PTR)LoadIcon(nullptr, IDI_APPLICATION);
        com_ptr<IWICFormatConverter> converted;
        com_ptr<ID2D1Bitmap> result;
        com_ptr<IWICImagingFactory> f;
        com_ptr<IWICBitmap> bitmap;
        if (handle &&
            SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(f.put()))) &&
            SUCCEEDED(f->CreateBitmapFromHICON((HICON)handle, bitmap.put())) &&
            SUCCEEDED(f->CreateFormatConverter(converted.put())) &&
            SUCCEEDED(converted->Initialize(bitmap.get(), GUID_WICPixelFormat32bppPBGRA,
                                            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
            ctx->CreateBitmapFromWicBitmap(converted.get(), nullptr, result.put());
        if (owned)
            DestroyIcon(owned);
        return result;
    }
    void cover(ID2D1Bitmap *image, Box b, float a) {
        if (!image || b.w <= 0 || b.h <= 0)
            return;
        auto size = image->GetSize();
        float scale = std::max(b.w / size.width, b.h / size.height);
        float dx = (size.width - b.w / scale) / 2, dy = (size.height - b.h / scale) / 2;
        auto destRect = b.rect(), src = RectF(dx, dy, size.width - dx, size.height - dy);
        ctx->DrawBitmap(image, &destRect, a, D2D1_INTERPOLATION_MODE_LINEAR, &src);
    }
    void finish() {
        winrt::check_hresult(ctx->EndDraw());
        winrt::check_hresult(swap->Present(1, 0));
        winrt::check_hresult(dc->Commit());
    }
    void box(Box r, float radius, UINT rgb, float alpha, float border = 0) {
        brush->SetColor(ColorF(rgb, std::clamp(alpha, 0.f, 1.f)));
        auto shape = RoundedRect(r.rect(), radius, radius);
        if (border)
            ctx->DrawRoundedRectangle(shape, brush.get(), border);
        else
            ctx->FillRoundedRectangle(shape, brush.get());
    }
    void label(const wstring &t, Box b, float a, bool center = true, UINT ink = 0xffffff) {
        if (b.w < 2 || b.h < 2)
            return;
        font->SetTextAlignment(center ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING);
        brush->SetColor(ColorF(ink, std::clamp(a, 0.f, 1.f)));
        ctx->DrawText(t.c_str(), UINT(t.size()), font.get(), b.rect(), brush.get(),
                      D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
};
inline void backdrop(HWND w, int mode) {
    // Transient window attribute. Never patch DWM or change global transparency.
    struct Accent {
        int state, flags;
        DWORD tint;
        int animation;
    } accent{mode == 2 ? 3 : 0, 0, 0, 0};
    struct Attr {
        DWORD attr;
        void *value;
        SIZE_T size;
    } data{19, &accent, sizeof accent};
    using Apply = BOOL(WINAPI *)(HWND, Attr *);
    static auto apply =
        reinterpret_cast<Apply>(GetProcAddress(GetModuleHandle(L"user32"), "SetWindowCompositionAttribute"));
    int type = mode == 3 ? DWMSBT_TRANSIENTWINDOW : mode == 4 ? DWMSBT_MAINWINDOW : DWMSBT_NONE;
    if (apply)
        apply(w, &data);
    DwmSetWindowAttribute(w, DWMWA_SYSTEMBACKDROP_TYPE, &type, sizeof type);
}
