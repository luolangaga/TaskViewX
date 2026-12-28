#include "genie.hpp"
#include <vector>
#include "minimize_pose.hpp"
#include <d3d11.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <dxgi1_2.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include "genie_vs.h"
#include "genie_ps.h"
namespace genie {
using winrt::check_hresult;
using winrt::com_ptr;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
struct Engine {
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> ctx;
    com_ptr<ID3D11VertexShader> vs;
    com_ptr<ID3D11PixelShader> ps;
    com_ptr<ID3D11SamplerState> sampler;
    com_ptr<ID3D11Buffer> constants;
    com_ptr<IDXGIFactory2> factory;
    com_ptr<IDCompositionDevice> dc;
    Direct3D11::IDirect3DDevice interop{nullptr};
    void init() {
        check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                        D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                                        device.put(), nullptr, ctx.put()));
        auto dx = device.as<IDXGIDevice>();
        com_ptr<IDXGIAdapter> adapter;
        check_hresult(dx->GetAdapter(adapter.put()));
        check_hresult(adapter->GetParent(IID_PPV_ARGS(factory.put())));
        check_hresult(DCompositionCreateDevice(dx.get(), IID_PPV_ARGS(dc.put())));
        com_ptr<IInspectable> inspectable;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dx.get(), inspectable.put()));
        interop = inspectable.as<Direct3D11::IDirect3DDevice>();
        check_hresult(device->CreateVertexShader(genie_vs, sizeof genie_vs, nullptr, vs.put()));
        check_hresult(device->CreatePixelShader(genie_ps, sizeof genie_ps, nullptr, ps.put()));
        D3D11_SAMPLER_DESC s{};
        s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        s.MaxLOD = D3D11_FLOAT32_MAX;
        check_hresult(device->CreateSamplerState(&s, sampler.put()));
        D3D11_BUFFER_DESC b{48, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER};
        check_hresult(device->CreateBuffer(&b, nullptr, constants.put()));
    }
};
struct Picture {
    HWND source{};
    DWORD pid{}, tid{};
    RECT box{};
    com_ptr<ID3D11ShaderResourceView> view;
    unsigned bytes{};
};
struct Scene {
    Picture pic;
    Direct3D11CaptureFramePool pool{nullptr};
    GraphicsCaptureSession session{nullptr};
    com_ptr<IDXGISwapChain1> chain;
    com_ptr<IDCompositionTarget> dest;
    com_ptr<IDCompositionVisual> root;
    com_ptr<ID3D11RenderTargetView> output;
    D3D11_VIEWPORT viewport{};
    void close() {
        try {
            if (session)
                session.Close();
        } catch (...) {
        }
        try {
            if (pool)
                pool.Close();
        } catch (...) {
        }
        session = nullptr;
        pool = nullptr;
    }
};
static Engine gpu;
static Scene scene;
// The host message loop owns the cache and receives out-of-context destroy events.
static std::vector<Picture> cache;
static bool alive(const Picture &pic) {
    DWORD pid{};
    return pic.source && GetWindowThreadProcessId(pic.source, &pid) == pic.tid && pid == pic.pid;
}
void destroyed(HWND window) {
    std::erase_if(cache, [window](const Picture &pic) { return pic.source == window; });
    if (scene.pic.source == window)
        scene.pic.source = nullptr;
}
unsigned cachedWindows() { return static_cast<unsigned>(cache.size()); }
static void prune() {
    std::erase_if(cache, [](const Picture &pic) { return !alive(pic); });
}
unsigned cacheBytes(bool largest) {
    unsigned bytes = 0;
    for (auto &entry : cache)
        bytes = largest ? std::max(bytes, entry.bytes) : bytes + entry.bytes;
    return bytes;
}
// Copy only the lower mip levels into a separate resource. A view of the
// original mip tail would keep the full-resolution allocation alive.
static bool compact(Picture &pic, unsigned limit) try {
    com_ptr<ID3D11Resource> src;
    pic.view->GetResource(src.put());
    D3D11_TEXTURE2D_DESC d{};
    src.as<ID3D11Texture2D>()->GetDesc(&d);
    UINT first = 0;
    for (;;) {
        uint64_t bytes = 0, aligned = 0;
        for (UINT i = 0; i < d.MipLevels; ++i) {
            uint64_t row = 4ull * std::max(1u, d.Width >> i), rows = std::max(1u, d.Height >> i);
            bytes += row * rows;
            aligned += ((row + 255) & ~255ull) * rows;
        }
        if (((aligned + 65535) & ~65535ull) <= limit) {
            pic.bytes = unsigned(bytes);
            break;
        }
        if (d.MipLevels <= 1)
            return false;
        ++first;
        --d.MipLevels;
        d.Width = std::max(1u, d.Width / 2);
        d.Height = std::max(1u, d.Height / 2);
    }
    if (!first)
        return true;
    d.MiscFlags = 0;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    com_ptr<ID3D11Texture2D> reduced;
    check_hresult(gpu.device->CreateTexture2D(&d, nullptr, reduced.put()));
    for (UINT i = 0; i < d.MipLevels; ++i)
        gpu.ctx->CopySubresourceRegion(reduced.get(), i, 0, 0, 0, src.get(), first + i, nullptr);
    com_ptr<ID3D11ShaderResourceView> view;
    check_hresult(gpu.device->CreateShaderResourceView(reduced.get(), nullptr, view.put()));
    pic.view = std::move(view);
    return true;
} catch (...) {
    return false;
}
static void retain(Picture &pic) {
    constexpr unsigned perWindow = 2'000'000, total = 32'000'000;
    if (!compact(pic, perWindow))
        return;
    auto old = std::find_if(cache.begin(), cache.end(),
                            [&](const Picture &entry) { return entry.source == pic.source; });
    if (old != cache.end())
        *old = std::move(pic);
    else {
        try {
            cache.push_back(std::move(pic));
        } catch (const std::bad_alloc &) {
            return;
        }
    }
    while (cacheBytes(false) > total) {
        auto largest = std::max_element(cache.begin(), cache.end(),
                                        [](const Picture &a, const Picture &b) { return a.bytes < b.bytes; });
        if (!compact(*largest, largest->bytes - 1))
            break;
    }
}
void warm() {
    if (gpu.constants)
        return;
    try {
        gpu.init();
        // Resolve capture services before a short button press. No capture item or session here.
        auto probe = Direct3D11CaptureFramePool::CreateFreeThreaded(
            gpu.interop, DirectXPixelFormat::B8G8R8A8UIntNormalized, 1, {32, 32});
        probe.Close();
    } catch (...) {
        gpu = {};
    }
}
void shutdown() {
    clear(false);
    cache = {};
    gpu = {};
}
void clear(bool remember) {
    scene.close();
    if (remember && scene.pic.view && alive(scene.pic))
        retain(scene.pic);
    if (scene.chain && gpu.ctx)
        gpu.ctx->ClearState();
    scene = {};
    if (gpu.device && FAILED(gpu.device->GetDeviceRemovedReason())) {
        gpu = {};
        cache = {};
    }
}
bool prepare(HWND window, HWND overlay, RECT &box, POINT origin, bool open) try {
    prune();
    if (!gpu.constants)
        warm();
    DWORD pid{};
    auto tid = GetWindowThreadProcessId(window, &pid);
    if (!tid || !gpu.constants)
        return false;
    auto &pic = scene.pic;
    if (open) {
        auto saved = std::find_if(cache.begin(), cache.end(), [&](const Picture &entry) {
            return entry.source == window && entry.pid == pid && entry.tid == tid;
        });
        if (saved == cache.end())
            return false;
        // Hold a reference during playback, including when a restore is interrupted.
        pic = *saved;
        pic.box = box;
    } else {
        RECT frame{};
        if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof frame)))
            return false;
        OffsetRect(&frame, -origin.x, -origin.y);
        auto factory = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        GraphicsCaptureItem item{nullptr};
        check_hresult(
            factory->CreateForWindow(window, winrt::guid_of<GraphicsCaptureItem>(), winrt::put_abi(item)));
        auto size = item.Size();
        if (size.Width <= 0 || size.Height <= 0 || int64_t(size.Width) * size.Height > 9000000)
            return false;
        pic = {window, pid, tid, frame};
        scene.pool = Direct3D11CaptureFramePool::CreateFreeThreaded(
            gpu.interop, DirectXPixelFormat::B8G8R8A8UIntNormalized, 1, size);
        scene.session = scene.pool.CreateCaptureSession(item);
        scene.session.IsCursorCaptureEnabled(false);
        scene.session.StartCapture();
    }
    RECT r{};
    GetClientRect(overlay, &r);
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = r.right;
    d.Height = r.bottom;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    check_hresult(
        gpu.factory->CreateSwapChainForComposition(gpu.device.get(), &d, nullptr, scene.chain.put()));
    com_ptr<ID3D11Texture2D> buffer;
    check_hresult(scene.chain->GetBuffer(0, IID_PPV_ARGS(buffer.put())));
    check_hresult(gpu.device->CreateRenderTargetView(buffer.get(), nullptr, scene.output.put()));
    check_hresult(gpu.dc->CreateTargetForHwnd(overlay, TRUE, scene.dest.put()));
    check_hresult(gpu.dc->CreateVisual(scene.root.put()));
    check_hresult(scene.root->SetContent(scene.chain.get()));
    check_hresult(scene.dest->SetRoot(scene.root.get()));
    check_hresult(gpu.dc->Commit());
    scene.viewport = {0, 0, float(r.right), float(r.bottom), 0, 1};
    box = pic.box;
    return true;
} catch (...) {
    clear(false);
    return false;
}
bool reuse() {
    auto &pic = scene.pic;
    if (!alive(pic))
        return false;
    for (auto &old : cache) {
        if (old.source == pic.source && old.pid == pic.pid && old.tid == pic.tid) {
            pic.view = old.view;
            scene.close();
            return true;
        }
    }
    return false;
}
bool ready() try {
    if (scene.pic.view)
        return true;
    if (!scene.pool)
        return false;
    auto frame = scene.pool.TryGetNextFrame();
    if (!frame)
        return false;
    auto surface = frame.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
    com_ptr<ID3D11Texture2D> texture, copy;
    check_hresult(surface->GetInterface(IID_PPV_ARGS(texture.put())));
    D3D11_TEXTURE2D_DESC d{};
    texture->GetDesc(&d);
    if (frame.ContentSize().Width != int(d.Width) || frame.ContentSize().Height != int(d.Height))
        return false;
    d.MipLevels = 0;
    d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    check_hresult(gpu.device->CreateTexture2D(&d, nullptr, copy.put()));
    gpu.ctx->CopySubresourceRegion(copy.get(), 0, 0, 0, 0, texture.get(), 0, nullptr);
    check_hresult(gpu.device->CreateShaderResourceView(copy.get(), nullptr, scene.pic.view.put()));
    gpu.ctx->GenerateMips(scene.pic.view.get());
    frame.Close();
    scene.close();
    return true;
} catch (...) {
    scene.close();
    return false;
}
bool draw(float t, POINT anchor, float radius) {
    auto c = gpu.ctx.get();
    auto r = scene.pic.box;
    Funnel f(t);
    float data[] = {float(r.left),   float(r.top),    float(r.right), float(r.bottom),
                    float(anchor.x), float(anchor.y), radius,         f.opacity,
                    f.top,           f.bottom,        f.bend,         0};
    c->UpdateSubresource(gpu.constants.get(), 0, nullptr, data, 0, 0);
    auto output = scene.output.get();
    c->OMSetRenderTargets(1, &output, nullptr);
    c->RSSetViewports(1, &scene.viewport);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->VSSetShader(gpu.vs.get(), nullptr, 0);
    c->PSSetShader(gpu.ps.get(), nullptr, 0);
    auto sampler = gpu.sampler.get();
    auto view = scene.pic.view.get();
    auto constants = gpu.constants.get();
    c->PSSetSamplers(0, 1, &sampler);
    c->PSSetShaderResources(0, 1, &view);
    c->PSSetConstantBuffers(0, 1, &constants);
    c->Draw(3, 0);
    return SUCCEEDED(scene.chain->Present(0, 0));
}
} // namespace genie
