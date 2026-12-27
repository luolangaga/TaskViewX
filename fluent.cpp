#include <windows.h>
#undef GetCurrentTime
#include <MddBootstrap.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <cmath>
#include <chrono>
#include <memory>
#include <vector>
namespace {
using namespace winrt;
using namespace winrt::Microsoft::UI;
using namespace winrt::Microsoft::UI::Composition;
using namespace winrt::Microsoft::UI::Content;
using namespace winrt::Windows::Foundation::Numerics;
struct MotionHost {
    Dispatching::DispatcherQueueController controller{nullptr};
    Compositor compositor{nullptr};
    DesktopChildSiteBridge bridge{nullptr};
    Xaml::Hosting::WindowsXamlManager manager{nullptr};
    Xaml::Hosting::DesktopWindowXamlSource source{nullptr};
    Xaml::Controls::Canvas panel{nullptr};
    Xaml::Controls::Border outline{nullptr};
    Visual visual{nullptr};
    Xaml::Media::TranslateTransform shift{nullptr};
    Xaml::Media::Animation::Storyboard glide{nullptr};
    std::vector<Xaml::Controls::TextBlock> captions;
    size_t used = 0;
    Xaml::Media::Animation::CubicEase enter{nullptr};
    Xaml::Media::Animation::SineEase leave{nullptr};
    Xaml::Media::SolidColorBrush labelInk{nullptr};
    UINT labelColor = ~0u;
    void caption(LPCWSTR text, float x, float y, float w, UINT rgbText, float opacity) {
        if (used == captions.size()) {
            Xaml::Controls::TextBlock t;
            t.FontSize(14);
            t.TextTrimming(Xaml::TextTrimming::CharacterEllipsis);
            t.TextWrapping(Xaml::TextWrapping::NoWrap);
            t.IsHitTestVisible(false);
            panel.Children().InsertAt(0, t);
            captions.push_back(t);
        }
        auto &t = captions[used++];
        if (t.Text() != text)
            t.Text(text);
        if (labelColor != rgbText) {
            labelInk = Xaml::Media::SolidColorBrush(
                Windows::UI::Color{255, BYTE(rgbText >> 16), BYTE(rgbText >> 8), BYTE(rgbText)});
            labelColor = rgbText;
        }
        if (t.Foreground() != labelInk)
            t.Foreground(labelInk);
        t.Width(std::max(1.f, w));
        t.TextAlignment(opacity < 0 ? Xaml::TextAlignment::Center : Xaml::TextAlignment::Left);
        t.Opacity(std::abs(opacity));
        Xaml::Controls::Canvas::SetLeft(t, x);
        Xaml::Controls::Canvas::SetTop(t, y);
    }
    void finishLabels() {
        for (size_t i = used; i < captions.size(); i++)
            captions[i].Opacity(0);
        used = 0;
    }
    float3 goal{};
    bool fresh = true;
    UINT rgb = 0;
    void open(HWND h) {
        if (!Dispatching::DispatcherQueue::GetForCurrentThread())
            controller = Dispatching::DispatcherQueueController::CreateOnCurrentThread();
        manager = Xaml::Hosting::WindowsXamlManager::InitializeForCurrentThread();
        source = Xaml::Hosting::DesktopWindowXamlSource();
        source.Initialize(GetWindowIdFromWindow(h));
        bridge = source.SiteBridge();
        RECT r{};
        GetClientRect(h, &r);
        bridge.MoveAndResize({0, 0, r.right, r.bottom});
        enter = Xaml::Media::Animation::CubicEase();
        leave = Xaml::Media::Animation::SineEase();
        enter.EasingMode(Xaml::Media::Animation::EasingMode::EaseOut);
        leave.EasingMode(Xaml::Media::Animation::EasingMode::EaseInOut);
        panel = Xaml::Controls::Canvas();
        panel.IsHitTestVisible(false);
        outline = Xaml::Controls::Border();
        shift = Xaml::Media::TranslateTransform();
        outline.RenderTransform(shift);
        outline.CornerRadius({9, 9, 9, 9});
        outline.BorderThickness({2.5, 2.5, 2.5, 2.5});
        outline.IsHitTestVisible(false);
        panel.Children().Append(outline);
        source.Content(panel);
        bridge.Show();
        visual = Xaml::Hosting::ElementCompositionPreview::GetElementVisual(outline);
        compositor = visual.Compositor();
        auto child = GetWindowFromWindowId(bridge.WindowId());
        if (child && child != h)
            SetWindowLongPtr(child, GWL_EXSTYLE,
                             GetWindowLongPtr(child, GWL_EXSTYLE) | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
    }
    void place(float x, float y, float w, float h, float k, UINT accent, float alpha, int ms) {
        finishLabels();
        outline.Visibility(Xaml::Visibility::Visible);
        float3 to{x / k - 1.25f, y / k - 1.25f, 0};
        outline.Width(w / k + 2.5);
        outline.Height(h / k + 2.5);
        if (rgb != accent) {
            rgb = accent;
            outline.BorderBrush(Xaml::Media::SolidColorBrush(
                Windows::UI::Color{255, BYTE(rgb >> 16), BYTE(rgb >> 8), BYTE(rgb)}));
        }
        if (fresh || goal.x != to.x || goal.y != to.y) {
            using namespace Xaml::Media::Animation;
            double start = shift.X();
            if (glide) {
                glide.Stop();
                glide = nullptr;
            }
            shift.Y(to.y);
            shift.X(to.x);
            if (!fresh && ms && start != to.x) {
                glide = Storyboard();
                DoubleAnimation move;
                move.From(start);
                move.To(to.x);
                move.Duration(Xaml::DurationHelper::FromTimeSpan(std::chrono::milliseconds(ms)));
                CubicEase ease;
                ease.EasingMode(EasingMode::EaseOut);
                move.EasingFunction(ease);
                Storyboard::SetTarget(move, shift);
                Storyboard::SetTargetProperty(move, L"X");
                glide.Children().Append(move);
                glide.Begin();
            }
        }
        if (fresh) {
            visual.StopAnimation(L"Opacity");
            visual.Opacity(alpha);
        } else if (alpha < 1 && !fading) {
            fade(95);
        }
        goal = to;
        fresh = false;
    }
    bool fading = false;
    void fade(int ms) {
        auto fadeOut = compositor.CreateScalarKeyFrameAnimation();
        fadeOut.InsertKeyFrame(1, 0, compositor.CreateCubicBezierEasingFunction({.36f, 0}, {.65f, 1}));
        fadeOut.Duration(std::chrono::milliseconds(ms));
        visual.StartAnimation(L"Opacity", fadeOut);
        fading = true;
    }
    ~MotionHost() {
        try {
            if (source)
                source.Close();
        } catch (...) {
        }
    }
};
} // namespace
HRESULT openMotion(HWND h, void **out) noexcept {
    try {
        static HRESULT result = MddBootstrapInitialize(0x10008, nullptr, {});
        winrt::check_hresult(result);
        auto host = std::make_unique<MotionHost>();
        host->open(h);
        *out = host.release();
        return S_OK;
    } catch (...) {
        return winrt::to_hresult();
    }
}
bool xamlCaption(void *handle, LPCWSTR text, float x, float y, float w, UINT ink, float opacity) noexcept {
    if (!handle)
        return false;
    try {
        static_cast<MotionHost *>(handle)->caption(text, x, y, w, ink, opacity);
        return true;
    } catch (...) {
        return false;
    }
}
void endMotion(void *handle) noexcept { delete static_cast<MotionHost *>(handle); }
void resetMotion(void *handle) noexcept {
    if (auto p = static_cast<MotionHost *>(handle)) {
        p->fresh = true;
        p->fading = false;
    }
}
void placeMotion(void *handle, float x, float y, float w, float h, float k, UINT rgb, float alpha, int ms,
                 int fadeMs) {
    auto p = static_cast<MotionHost *>(handle);
    p->place(x, y, w, h, k, rgb, alpha, ms);
    if (fadeMs)
        p->fade(fadeMs);
}
float overviewEase(void *handle, float t, bool closing) noexcept {
    try {
        if (auto p = static_cast<MotionHost *>(handle))
            return float(closing ? p->leave.Ease(t) : p->enter.Ease(t));
    } catch (...) {
    }
    return closing ? t * t * (3 - 2 * t) : 1 - (1 - t) * (1 - t) * (1 - t);
}
bool overviewLabels(void *handle) noexcept {
    try {
        if (auto p = static_cast<MotionHost *>(handle)) {
            p->finishLabels();
            p->outline.Visibility(Xaml::Visibility::Collapsed);
            p->fresh = true;
            p->fading = false;
            return true;
        }
    } catch (...) {
    }
    return false;
}
