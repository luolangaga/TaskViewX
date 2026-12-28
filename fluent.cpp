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
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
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
struct IslandApplication : Xaml::ApplicationT<IslandApplication, Xaml::Markup::IXamlMetadataProvider> {
    Xaml::XamlTypeInfo::XamlControlsXamlMetaDataProvider provider;
    Xaml::Markup::IXamlType GetXamlType(Windows::UI::Xaml::Interop::TypeName const &name) {
        return provider.GetXamlType(name);
    }
    Xaml::Markup::IXamlType GetXamlType(hstring const &name) { return provider.GetXamlType(name); }
    com_array<Xaml::Markup::XmlnsDefinition> GetXmlnsDefinitions() { return provider.GetXmlnsDefinitions(); }
};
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
    size_t used = 0, closeUsed = 0;
    std::vector<Xaml::Controls::Border> closeButtons;
    void closeButton(float x, float y, float alpha) {
        using namespace Xaml::Controls;
        if (closeUsed == closeButtons.size()) {
            Border button;
            button.Width(27);
            button.Height(27);
            button.CornerRadius({6, 6, 6, 6});
            button.Background(Xaml::Media::SolidColorBrush(Windows::UI::Color{220, 32, 32, 32}));
            FontIcon icon;
            icon.Glyph(L"\uE711");
            icon.FontSize(12);
            icon.Foreground(Xaml::Media::SolidColorBrush(Windows::UI::Color{255, 255, 255, 255}));
            button.Child(icon);
            button.IsHitTestVisible(false);
            panel.Children().Append(button);
            closeButtons.push_back(button);
        }
        auto button = closeButtons[closeUsed++];
        Canvas::SetLeft(button, x);
        Canvas::SetTop(button, y);
        button.Opacity(alpha);
    }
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
        for (size_t i = closeUsed; i < closeButtons.size(); ++i)
            closeButtons[i].Opacity(0);
        closeUsed = 0;
    }
    float3 goal{};
    bool fresh = true;
    UINT rgb = 0;
    void open(HWND h) {
        if (!Dispatching::DispatcherQueue::GetForCurrentThread())
            controller = Dispatching::DispatcherQueueController::CreateOnCurrentThread();
        static auto app = make<IslandApplication>();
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
    void place(float x, float y, float w, float h, float k, UINT accent, float alpha, int ms, float radius) {
        finishLabels();
        outline.Visibility(Xaml::Visibility::Visible);
        double r = radius < 0 ? 9.0 : radius;
        if (outline.CornerRadius().TopLeft != r)
            outline.CornerRadius({r, r, r, r});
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
        if (fresh || radius >= 0) {
            if (fresh || fading)
                visual.StopAnimation(L"Opacity");
            fading = false;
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
bool xamlClose(void *p, float x, float y, float alpha) noexcept {
    if (!p)
        return false;
    try {
        static_cast<MotionHost *>(p)->closeButton(x, y, alpha);
        return true;
    } catch (...) {
        return false;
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
                 int fadeMs, float radius) {
    auto p = static_cast<MotionHost *>(handle);
    p->place(x, y, w, h, k, rgb, alpha, ms, radius);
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

#include "menu.hpp"
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.System.h>
namespace {
struct PopupResult {
    int id = 0;
    bool closed = false;
};
struct PopupHost {
    HWND hwnd{};
    Xaml::Hosting::DesktopWindowXamlSource source{nullptr};
    ~PopupHost() {
        try {
            if (source)
                source.Close();
        } catch (...) {
        }
        if (hwnd)
            DestroyWindow(hwnd);
    }
};
} // namespace
int showFluent(HWND owner, POINT pt, bool light, const std::vector<MenuChoice> &choices, LPCWSTR prompt,
               bool confirm, std::wstring *input) noexcept {
    try {
        using namespace Xaml::Controls;
        if (!Dispatching::DispatcherQueue::GetForCurrentThread())
            return -1;
        RECT r{};
        bool standalone = !IsWindowVisible(owner);
        if (standalone) {
            MONITORINFO mon{sizeof mon};
            if (!GetMonitorInfo(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mon))
                return -1;
            r = mon.rcWork;
        } else if (!GetWindowRect(owner, &r))
            return -1;
        PopupHost host;
        host.hwnd =
            CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, L"STATIC",
                           L"TaskViewX.Flyout", WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                           standalone ? nullptr : owner, nullptr, GetModuleHandle(nullptr), nullptr);
        if (!host.hwnd)
            return -1;
        host.source = Xaml::Hosting::DesktopWindowXamlSource();
        host.source.Initialize(GetWindowIdFromWindow(host.hwnd));
        auto bridge = host.source.SiteBridge();
        bridge.MoveAndResize({0, 0, r.right - r.left, r.bottom - r.top});
        Grid root;
        try {
            auto resources = Xaml::Application::Current().Resources().MergedDictionaries();
            if (!resources.Size())
                resources.Append(XamlControlsResources());
        } catch (...) {
        }
        root.RequestedTheme(light ? Xaml::ElementTheme::Light : Xaml::ElementTheme::Dark);
        root.Background(Xaml::Media::SolidColorBrush(Windows::UI::Color{1, 0, 0, 0}));
        host.source.Content(root);
        bridge.Show();
        ShowWindow(host.hwnd, SW_SHOW);
        SetForegroundWindow(host.hwnd);
        SetFocus(GetWindowFromWindowId(bridge.WindowId()));
        auto loaded = GetTickCount64() + 500;
        while (!root.IsLoaded() && GetTickCount64() < loaded) {
            MSG event{};
            if (PeekMessage(&event, nullptr, 0, 0, PM_REMOVE)) {
                if (event.message == WM_QUIT) {
                    PostQuitMessage(int(event.wParam));
                    return 0;
                }
                TranslateMessage(&event);
                DispatchMessage(&event);
            } else
                Sleep(1);
        }
        if (!root.IsLoaded())
            return -1;
        root.UpdateLayout();
        auto result = std::make_shared<PopupResult>();
        MenuFlyout menu{nullptr};
        ContentDialog dialog{nullptr};
        TextBox edit{nullptr};
        if (prompt) {
            dialog = ContentDialog();
            dialog.XamlRoot(root.XamlRoot());
            dialog.RequestedTheme(root.RequestedTheme());
            dialog.Title(box_value(hstring(prompt)));
            if (input) {
                edit = TextBox();
                edit.Text(*input);
                edit.SelectAll();
                dialog.Content(edit);
            }
            if (confirm)
                dialog.PrimaryButtonText(input ? L"保存" : L"删除");
            dialog.CloseButtonText(confirm ? L"取消" : L"确定");
            dialog.DefaultButton(ContentDialogButton::Close);
            dialog.Closed([result](auto const &, ContentDialogClosedEventArgs const &args) {
                result->id = args.Result() == ContentDialogResult::Primary;
                result->closed = true;
            });
            dialog.ShowAsync();
        } else {
            menu = MenuFlyout();
            auto append = [result](auto list, MenuChoice const &choice) {
                MenuFlyoutItem item;
                item.Text(choice.title);
                item.IsEnabled(choice.enabled);
                if (choice.id == 5)
                    item.KeyboardAcceleratorTextOverride(L"Delete");
                if (choice.checked) {
                    SymbolIcon icon(Symbol::Accept);
                    item.Icon(icon);
                }
                item.Click([result, id = choice.id](auto const &, auto const &) { result->id = id; });
                list.Append(item);
            };
            for (auto &c : choices) {
                if (c.children.empty())
                    append(menu.Items(), c);
                else {
                    MenuFlyoutSubItem child;
                    child.Text(c.title);
                    for (auto &row : c.children)
                        append(child.Items(), row);
                    menu.Items().Append(child);
                }
            }
            menu.Closed([result](auto const &, auto const &) { result->closed = true; });
            float scale = GetDpiForWindow(host.hwnd) / 96.f;
            menu.ShouldConstrainToRootBounds(true);
            menu.ShowAt(root, Windows::Foundation::Point{(pt.x - r.left) / scale, (pt.y - r.top) / scale});
        }
        MSG m{};
        while (!result->closed && (standalone || IsWindowVisible(owner)) && IsWindow(host.hwnd)) {
            int ok = GetMessage(&m, nullptr, 0, 0);
            if (ok <= 0) {
                if (!ok)
                    PostQuitMessage(int(m.wParam));
                break;
            }
            if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE)
                break;
            if (menu && m.message == WM_KEYDOWN && m.wParam == VK_DELETE) {
                for (auto &c : choices)
                    if (c.id == 5)
                        result->id = 5;
                break;
            }
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        if (menu)
            menu.Hide();
        if (dialog)
            dialog.Hide();
        if (edit && result->id)
            *input = edit.Text().c_str();
        return result->id;
    } catch (...) {
        return -1;
    }
}
