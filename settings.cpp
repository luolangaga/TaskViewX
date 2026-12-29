#include "config.hpp"
#include "update.hpp"
#include "minimize_pose.hpp"
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <shellapi.h>
#include <vector>
#include <shlwapi.h>
#include <MddBootstrap.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Text.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.UI.h>
#include <commdlg.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using namespace Windows::Foundation;
using namespace std::literals;
void run(LPCWSTR flag) {
    auto path = exe(L"TaskViewX.exe");
    ShellExecute(nullptr, L"open", path.c_str(), flag, nullptr, SW_SHOW);
}
void notify() {
    if (auto h = FindWindow(engine, nullptr))
        PostMessage(h, CONFIG, 0, 0);
}
struct Settings : ApplicationT<Settings, Markup::IXamlMetadataProvider> {
    XamlTypeInfo::XamlControlsXamlMetaDataProvider provider;
    Markup::IXamlType GetXamlType(Windows::UI::Xaml::Interop::TypeName const &name) {
        return provider.GetXamlType(name);
    }
    Markup::IXamlType GetXamlType(hstring const &name) { return provider.GetXamlType(name); }
    com_array<Markup::XmlnsDefinition> GetXmlnsDefinitions() { return provider.GetXmlnsDefinitions(); }

    Window window{nullptr};
    bool en = option(L"General", L"English", 0), alt = false;
    StackPanel root{nullptr};
    std::vector<std::pair<wstring, Border>> entries;
    LPCWSTR t(LPCWSTR zh, LPCWSTR eng) { return en ? eng : zh; }
    LPCWSTR section() { return alt ? L"Alt" : L"Win"; }
    TextBlock text(LPCWSTR value, double size = 14) {
        TextBlock b;
        b.Text(value);
        b.FontSize(size);
        b.TextWrapping(TextWrapping::Wrap);
        b.VerticalAlignment(VerticalAlignment::Center);
        return b;
    }
    StackPanel line() {
        StackPanel p;
        p.Orientation(Orientation::Horizontal);
        p.Spacing(10);
        return p;
    }
    Button button(StackPanel const &p, LPCWSTR title, auto action) {
        Button b;
        b.Content(box_value(hstring(title)));
        b.CornerRadius({4, 4, 4, 4});
        b.Click([action](auto &&, auto &&) { action(); });
        p.Children().Append(b);
        return b;
    }
    void row(StackPanel const &p, LPCWSTR title, FrameworkElement control) {
        Grid g;
        g.Padding({18, 13, 18, 13});
        g.ColumnSpacing(8);
        ColumnDefinition c, d;
        c.Width({1, GridUnitType::Star});
        d.Width({1, GridUnitType::Auto});
        g.ColumnDefinitions().Append(c);
        g.ColumnDefinitions().Append(d);
        auto b = text(title);
        g.Children().Append(b);
        Grid::SetColumn(control, 1);
        g.Children().Append(control);
        auto box =
            Markup::XamlReader::Load(
                LR"(<Border xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" CornerRadius="6" Background="{ThemeResource CardBackgroundFillColorDefaultBrush}" BorderBrush="{ThemeResource CardStrokeColorDefaultBrush}" BorderThickness="1"/>)")
                .as<Border>();
        box.Child(g);
        p.Children().Append(box);
        entries.emplace_back(title, box);
    }
    void choice(StackPanel const &p, LPCWSTR title, LPCWSTR key, int initial,
                std::initializer_list<LPCWSTR> options) {
        ComboBox c;
        c.Width(225);
        auto s = section();
        for (auto v : options)
            c.Items().Append(box_value(hstring(v)));
        c.SelectedIndex(option(s, key, initial, 0, int(options.size()) - 1));
        c.SelectionChanged([=, this](auto &&sender, auto &&) {
            int i = sender.template as<ComboBox>().SelectedIndex();
            if (i >= 0) {
                if (!wcscmp(key, L"Cards"))
                    preserveLayout(s);
                save(s, key, i);
                notify();
                if (!wcscmp(key, L"Material"))
                    page();
            }
        });
        row(p, title, c);
    }
    void slider(StackPanel const &p, LPCWSTR title, LPCWSTR key, int initial, int lo, int hi,
                bool general = false) {
        Slider c;
        c.Width(225);
        auto s = general ? L"General" : section();
        c.Minimum(lo);
        c.Maximum(hi);
        c.Value(option(s, key, initial, lo, hi));
        c.ValueChanged([=](auto &&, auto &&e) {
            save(s, key, int(e.NewValue()));
            notify();
        });
        row(p, title, c);
    }
    void file(bool load) {
        wchar_t name[260] = L"TaskViewX.ini";
        OPENFILENAME f{sizeof f};
        f.lpstrFile = name;
        f.nMaxFile = 260;
        f.lpstrFilter = L"TaskViewX\0*.ini\0";
        f.lpstrDefExt = L"ini";
        f.Flags = OFN_NOCHANGEDIR | (load ? OFN_FILEMUSTEXIST : OFN_OVERWRITEPROMPT);
        if (!(load ? GetOpenFileName(&f) : GetSaveFileName(&f)))
            return;
        for (auto s : {L"Alt", L"Win"}) {
            wchar_t data[8192]{};
            GetPrivateProfileSection(s, data, 8192, load ? name : ini.c_str());
            if (*data)
                WritePrivateProfileSection(s, data, load ? ini.c_str() : name);
        }
        if (load) {
            notify();
            page();
        }
    }
    NavigationView nav{nullptr};
    Grid chrome{nullptr};
    int sectionId = 1;
    void group(LPCWSTR title) {
        auto label = text(title, 15);
        label.FontWeight({600});
        label.Margin({0, 15, 0, 5});
        root.Children().Append(label);
    }
#include "minimize_options.hpp"
#include "layout_picker.hpp"
#include "guide.hpp"
    bool checkingUpdate = false;
    std::optional<tvxupdate::Result> updateResult;
    Button checkButton{nullptr}, releaseButton{nullptr};
    InfoBar updateInfo{nullptr};
    void showUpdateStatus() {
        if (!updateInfo) return;
        checkButton.IsEnabled(!checkingUpdate);
        releaseButton.Visibility(Visibility::Collapsed);
        updateInfo.IsOpen(checkingUpdate || updateResult.has_value());
        updateInfo.IsClosable(false);
        if (checkingUpdate) {
            updateInfo.Severity(InfoBarSeverity::Informational);
            updateInfo.Message(t(L"\u6b63\u5728\u68c0\u67e5\u66f4\u65b0\u2026", L"Checking for updates\u2026"));
            return;
        }
        if (!updateResult) return;
        auto const& r = *updateResult;
        if (r.status == tvxupdate::Result::Status::Unavailable) {
            updateInfo.Severity(InfoBarSeverity::Warning);
            updateInfo.Message(t(L"\u4e24\u4e2a\u53d1\u5e03\u6e90\u5747\u65e0\u6cd5\u83b7\u53d6\u6709\u6548\u7248\u672c\u4fe1\u606f\uff0c\u8bf7\u7a0d\u540e\u91cd\u8bd5\u3002",
                                 L"Could not obtain release information from either source. Try again later."));
            return;
        }
        std::wstring source = r.source == tvxupdate::Source::GitCode ? L"GitCode" : L"GitHub";
        std::wstring message;
        if (r.status == tvxupdate::Result::Status::Available) {
            updateInfo.Severity(InfoBarSeverity::Success);
            message = t(L"\u53d1\u73b0\u65b0\u7248\u672c\uff1a", L"New version: ");
            message += r.tag + L" (" + source + L"). ";
            message += t(L"\u8bf7\u5728\u53d1\u5e03\u9875\u624b\u52a8\u4e0b\u8f7d\u5e76\u9a8c\u8bc1\u3002", L"Download and verify manually on the release page.");
            releaseButton.Visibility(Visibility::Visible);
        } else {
            updateInfo.Severity(InfoBarSeverity::Informational);
            message = t(L"\u5f53\u524d\u7248\u672c\u5df2\u662f\u6b64\u53d1\u5e03\u6e90\u7684\u6700\u65b0\u53ef\u7528\u7248\u672c\u3002\u6765\u6e90\uff1a",
                        L"No newer compatible version found. Source: ");
            message += source;
        }
        updateInfo.Message(message);
    }
    fire_and_forget checkUpdates() {
        auto lifetime = get_strong();
        checkingUpdate = true;
        showUpdateStatus();
        apartment_context ui;
        co_await resume_background();
        tvxupdate::Result result;
        try {
            result = tvxupdate::check();
        } catch (...) {
        }
        try {
            co_await ui;
            checkingUpdate = false;
            updateResult = std::move(result);
            showUpdateStatus();
        } catch (...) {
            // Dispatcher has already shut down; no UI remains to update.
        }
    }
    void updates(StackPanel const& p) {
        group(t(L"\u8f6f\u4ef6\u66f4\u65b0", L"Updates"));
        auto actions = line();
        checkButton = button(actions, t(L"\u68c0\u67e5\u66f4\u65b0", L"Check for updates"), [this] {
            if (!checkingUpdate) checkUpdates();
        });
        releaseButton = button(actions, t(L"\u67e5\u770b\u53d1\u5e03\u9875", L"View releases"), [this] {
            if (updateResult && updateResult->status == tvxupdate::Result::Status::Available)
                ShellExecute(nullptr, L"open", tvxupdate::releasePage(updateResult->source), nullptr, nullptr, SW_SHOWNORMAL);
        });
        std::wstring label = t(L"\u5f53\u524d\u7248\u672c\uff1a", L"Current version: ");
        label += tvxupdate::currentTag;
        if (tvxupdate::currentPreview) label += t(L"\uff08\u9884\u89c8\u7248\uff09", L" (Preview)");
        row(p, label.c_str(), actions);
        updateInfo = InfoBar();
        p.Children().Append(updateInfo);
        showUpdateStatus();
    }

    void page() {
        updateInfo = nullptr;
        checkButton = nullptr;
        releaseButton = nullptr;
        stopPolling();
        illustrations.clear();
        entries.clear();
        alt = sectionId == 2;
        auto s = section();
        root = StackPanel();
        root.MaxWidth(880);
        root.Spacing(4);
        if (guide) {
            root.Margin({0, 0, 14, 8});
            guideHeader();
        } else {
            root.Margin({30, 24, 30, 36});
            auto title = text(sectionId == 0   ? t(L"常规", L"General")
                              : sectionId == 1 ? t(L"任务概览", L"Overview")
                              : sectionId == 4 ? t(L"三指快速切换", L"Quick switch")
                              : sectionId == 2 ? L"Alt + Tab"
                                               : t(L"触控板", L"Touchpad"),
                              28);
            title.FontWeight({600});
            root.Children().Append(title);
            auto hint = text(
                sectionId == 0
                    ? t(L"管理 TaskViewX 的运行状态和偏好设置。", L"Manage TaskViewX and your preferences.")
                : sectionId == 4 ? t(L"滑到边缘后继续向外滑并停住，开始连续滚动。越往外越快，稍微回拉就停。"
                                     L"松手切换到选中的窗口。",
                                     L"Swipe beyond the edge and hold to scroll. Push farther to "
                                     L"accelerate, pull back to stop. Release to switch.")
                : sectionId == 3 ? t(L"调整触控板的手势响应。", L"Adjust how touchpad gestures respond.")
                : alt ? t(L"按住 Alt 并轻按 Tab 选择窗口，松开 Alt 确认。",
                          L"Hold Alt and press Tab to select. Release Alt to switch.")
                      : t(L"按 Win + Tab 查看窗口。拖动窗口可以调整顺序或移动到另一个桌面。",
                          L"Press Win + Tab to see windows. Drag to reorder or move to another desktop."));
            hint.Opacity(.74);
            hint.Margin({0, 1, 0, 10});
            root.Children().Append(hint);
        }
        StackPanel p = root;
        Expander extra{nullptr};
        if (sectionId == 0) {
            if (!guide) {
                auto setup = line();
                button(setup, t(L"打开设置向导", L"Open setup guide"), [this] { showGuide(); });
                row(root, t(L"首次使用引导", L"Getting started"), setup);
            }
            if (!guide) updates(root);
            if (!guide || step == 5) {
                group(t(L"系统集成", L"System integration"));
                auto actions = line();
                button(actions, t(L"启用", L"Enable"), [] { run(L"--enable"); });
                button(actions, t(L"恢复 Windows", L"Restore Windows"), [this] {
                    save(L"General", L"Pad", 0);
                    run(L"--restore");
                    RegDeleteKeyValue(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                                      L"TaskViewX");
                    page();
                });
                row(root, t(L"快捷键接管", L"Shortcuts"), actions);
                minimizeOptions(p);
                ToggleSwitch boot;
                auto key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
                boot.IsOn(!RegGetValue(HKEY_CURRENT_USER, key, L"TaskViewX", RRF_RT_REG_SZ, nullptr, nullptr,
                                       nullptr));
                boot.Toggled([key](auto &&sender, auto &&) {
                    wstring cmd = L"\"" + exe(L"TaskViewX.exe") + L"\" --enable";
                    if (sender.template as<ToggleSwitch>().IsOn())
                        RegSetKeyValue(HKEY_CURRENT_USER, key, L"TaskViewX", REG_SZ, cmd.c_str(),
                                       DWORD((cmd.size() + 1) * 2));
                    else
                        RegDeleteKeyValue(HKEY_CURRENT_USER, key, L"TaskViewX");
                });
                row(p, t(L"登录后启动", L"Start at sign-in"), boot);

                auto rescue = text(
                    t(L"紧急退出    Ctrl + Alt + Shift + Esc", L"Emergency exit    Ctrl + Alt + Shift + Esc"),
                    13);
                rescue.Opacity(.72);
                rescue.Margin({4, 5, 0, 0});
                root.Children().Append(rescue);
            }
            if (!guide || step == 0) {
                group(t(L"应用外观", L"App preferences"));
                ComboBox theme;
                theme.Width(200);
                for (auto str : {t(L"跟随系统", L"System"), t(L"浅色", L"Light"), t(L"深色", L"Dark")})
                    theme.Items().Append(box_value(hstring(str)));
                theme.SelectedIndex(option(L"General", L"Theme", 0, 0, 2));
                theme.SelectionChanged([this](auto &&sender, auto &&) {
                    int index = sender.template as<ComboBox>().SelectedIndex();
                    if (index >= 0) {
                        save(L"General", L"Theme", index);
                        chrome.RequestedTheme(ElementTheme(index));
                        if (guide)
                            guide.RequestedTheme(chrome.RequestedTheme());
                    }
                });
                row(root, t(L"主题", L"Theme"), theme);
                ComboBox lang;
                lang.Width(200);
                lang.Items().Append(box_value(L"简体中文"));
                lang.Items().Append(box_value(L"English"));
                lang.SelectedIndex(en);
                lang.SelectionChanged([this](auto &&sender, auto &&) {
                    int index = sender.template as<ComboBox>().SelectedIndex();
                    if (index < 0)
                        return;
                    en = index == 1;
                    save(L"General", L"English", en);
                    if (guide)
                        page();
                    else
                        shell();
                });
                row(root, t(L"语言", L"Language"), lang);
                group(t(L"配置文件", L"Profiles"));
                auto io = line();
                button(io, t(L"导入", L"Import"), [this] { file(true); });
                button(io, t(L"导出", L"Export"), [this] { file(false); });
                row(root, t(L"两种视图的外观设置", L"Both profiles"), io);
            }
        } else if (sectionId == 4) {
            auto preview = line();
            button(preview, t(L"预览切换面板", L"Preview switcher"), [] { run(L"--demo-quick"); });
            row(root, t(L"实时窗口预览", L"Live previews"), preview);
            group(t(L"卡片与手势", L"Cards and gestures"));
            slider(root, t(L"每切换一个窗口的滑动距离（%）", L"Travel per window (%)"), L"QuickDistance", 13,
                   5, 40, true);
            slider(root, t(L"预览卡片宽度", L"Card width"), L"QuickWidth", 410, 240, 520, true);
            slider(root, t(L"边缘停留时间（毫秒）", L"Edge hold delay (ms)"), L"QuickDelay", 420, 120, 1200,
                   true);
            slider(root, t(L"自动滚动速度（每秒窗口数）", L"Windows per second"), L"QuickRate", 4, 1, 10,
                   true);
            ToggleSwitch wait;
            wait.IsOn(option(L"General", L"QuickStay", 0) != 0);
            wait.Toggled([](auto const &sender, auto const &) {
                save(L"General", L"QuickStay", sender.template as<ToggleSwitch>().IsOn());
            });
            row(root, t(L"松手后保留面板", L"Keep open after release"), wait);

            for (auto key :
                 {L"QuickTitle", L"QuickReverse", L"QuickSnapGroups", L"QuickIcons", L"QuickExpand"}) {
                bool titleSetting = !wcscmp(key, L"QuickTitle");
                ToggleSwitch sw;
                sw.IsOn(option(L"General", key, wcscmp(key, L"QuickReverse") != 0) != 0);
                sw.Toggled([key](auto const &sender, auto const &) {
                    save(L"General", key, sender.template as<ToggleSwitch>().IsOn());
                });
                row(root,
                    !wcscmp(key, L"QuickSnapGroups") ? t(L"显示 Windows 贴靠组", L"Show Windows Snap groups")
                    : !wcscmp(key, L"QuickIcons")    ? t(L"显示全部窗口图标", L"Show all window icons")
                    : !wcscmp(key, L"QuickExpand")   ? t(L"从预览展开窗口", L"Expand from preview")
                    : titleSetting                   ? t(L"显示窗口标题", L"Show window title")
                                                     : t(L"反转滑动方向", L"Reverse direction"),
                    sw);
            }
        } else if (sectionId == 3) {
            touchOption(false);
 if(GetSystemMetrics(SM_MAXIMUMTOUCHES)>=3){
 group(t(L"触摸屏",L"Touchscreen"));
 auto controls=line();
 button(controls,t(L"Windows 触摸设置",L"Windows touch settings"),[]{
 ShellExecute(nullptr,L"open",L"ms-settings:devices-touch",nullptr,nullptr,SW_SHOW);
 });
 row(root,t(L"系统三指手势",L"System gestures"),controls);
 auto info=text(t(L"直接跟手需要先在 Windows 触摸设置里关闭三指手势，以免两边同时响应。关闭这里的开关后，可在系统设置里恢复。",L"Turn off Windows three-finger touch gestures before enabling direct touch. Restore them in Windows Settings when done."),13);
 info.TextWrapping(TextWrapping::Wrap);info.Opacity(.76);root.Children().Append(info);
 ToggleSwitch sw;sw.IsOn(option(L"General",L"TouchScreen",0)!=0);
 sw.Toggled([](auto const& sender,auto const&){save(L"General",L"TouchScreen",sender.template as<ToggleSwitch>().IsOn());notify();});
 row(root,t(L"触摸屏直接跟手",L"Direct touchscreen gestures"),sw);
 group(t(L"手势设置",L"Gesture settings"));
 }

            ComboBox follow;
            follow.Width(225);
            follow.Items().Append(box_value(hstring(t(L"跟随手指（默认）", L"Follow fingers"))));
            follow.Items().Append(box_value(hstring(t(L"一划展开 / 收起", L"One swipe"))));
            follow.SelectedIndex(option(L"General", L"OneSwipe", 0));
            follow.SelectionChanged([](auto &&sender, auto &&) {
                save(L"General", L"OneSwipe", sender.template as<ComboBox>().SelectedIndex() == 1);
                notify();
            });
            row(root, t(L"三指上下滑动", L"Three-finger vertical swipe"), follow);

            slider(root, t(L"展开所需滑动距离", L"Swipe distance"), L"Distance", 28, 10, 90, true);
            group(t(L"手势操作", L"Gesture guide"));
            row(root, t(L"三指上下", L"Three fingers vertically"),
                text(t(L"上滑概览，下滑显示桌面，再上滑恢复窗口",
                       L"Up for overview, down for desktop, up again to restore")));
            row(root, t(L"三指左右", L"Three fingers sideways"), text(t(L"选择窗口", L"Select window")));
            row(root,t(L"四指手势",L"Four fingers"),text(t(L"由 Windows 管理",L"Managed by Windows")));
            auto note = text(t(L"跟手模式下停住手指，画面也会停住。反向滑动即可撤回。",
                               L"Pause to hold your position. Reverse direction to cancel."),
                             13);
            note.Opacity(.75);
            note.Margin({4, 8, 0, 0});
            root.Children().Append(note);
        } else {
            auto preview = line();
            auto play =
                button(preview, t(L"预览动画", L"Preview"), [this] { run(alt ? L"--demo-alt" : L"--demo"); });
            auto resources = Application::Current().Resources();
            if (resources.HasKey(box_value(L"AccentButtonStyle")))
                play.Style(
                    resources.Lookup(box_value(L"AccentButtonStyle")).as<Microsoft::UI::Xaml::Style>());
            row(root, alt ? L"Alt + Tab" : L"Win + Tab", preview);
            group(t(L"样式预设", L"Presets"));
            auto presets = line();
            for (int j = 0; j < 4; j++) {
                LPCWSTR names[] = {L"macOS", L"Windows", t(L"极简", L"Minimal"), t(L"性能", L"Fast")};
                auto presetButton = button(presets, names[j], [this, j, s] {
                    save(s, L"Preset", j);
                    save(s, L"Cards", j % 2);
                    save(s, L"Origin", 1);
                    save(s, L"Bottom", j == 1);
                    save(s, L"CaptionBottom", !(j % 2));
                    save(s, L"CaptionStyle", j == 2 ? 3 : j % 2);
                    save(s, L"DesktopStyle", j == 1 ? 1 : j == 2 ? 2 : 0);
                    save(s, L"Material", j == 1 ? 4 : j == 2 ? 0 : j == 0 ? 7 : 1);
                    save(s, L"Speed", j == 3 ? 42 : j == 0 ? 21 : 28);
                    save(s, L"Gap", j == 0 ? 30 : 20);
                    notify();
                    page();
                });
                if (j == option(s, L"Preset", 1, 0, 3) && resources.HasKey(box_value(L"AccentButtonStyle")))
                    presetButton.Style(
                        resources.Lookup(box_value(L"AccentButtonStyle")).as<Microsoft::UI::Xaml::Style>());
            }
            root.Children().Append(presets);

            group(t(L"外观与动效", L"Appearance and motion"));
            choice(root, t(L"视觉样式", L"Appearance"), L"Cards", 1,
                   {t(L"空间概览", L"Spatial overview"), t(L"窗口卡片", L"Window cards")});
            layoutPicker(false);
            layoutPicker(true);
            refreshArt();
            group(t(L"动画与背景", L"Motion and background"));
            choice(root, t(L"运动轨迹", L"Motion"), L"Origin", 1,
                   {t(L"从屏幕外飞入", L"Fly in from edges"), t(L"从原位置缩放", L"Scale from windows")});
            choice(root, t(L"窗口分组", L"Window grouping"), L"SnapGroups", 1,
                   {t(L"独立窗口", L"Individual windows"), t(L"显示 Windows 贴靠组", L"Show Windows Snap groups")});
            choice(root, t(L"背景", L"Background"), L"Material", 4,
                   {t(L"纯透明", L"Clear"), t(L"半透明", L"Tint"), t(L"实时模糊", L"Live blur"), L"Acrylic",
                    t(L"Mica 云母",L"Mica"), t(L"深色", L"Solid dark"), t(L"图片", L"Picture"),
                    t(L"桌面壁纸", L"Desktop wallpaper")});
            auto picture = line();
            button(picture, t(L"选择背景图片…", L"Choose picture…"), [this, s] {
                wchar_t path[MAX_PATH]{};
                OPENFILENAME f{sizeof f};
                f.lpstrFile = path;
                f.nMaxFile = MAX_PATH;
                f.lpstrFilter = L"Image\0*.jpg;*.jpeg;*.png;*.bmp\0";
                f.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
                if (GetOpenFileName(&f)) {
                    WritePrivateProfileString(s, L"Picture", path, ini.c_str());
                    save(s, L"Material", 6);
                    notify();
                    page();
                }
            });
            if (option(s, L"Material", 4, 0, 7) == 6)
                root.Children().Append(picture);
            slider(root, t(L"遮罩浓度", L"Tint opacity"), L"Opacity", 52, 0, 100);

            extra = Expander();
            extra.Margin({0, 12, 0, 0});
            extra.HorizontalAlignment(HorizontalAlignment::Stretch);
            extra.HorizontalContentAlignment(HorizontalAlignment::Stretch);
            extra.Header(box_value(hstring(t(L"高级设置", L"Advanced"))));
            p = StackPanel();
            p.Spacing(7);
            extra.Content(p);
            root.Children().Append(extra);
            choice(p, t(L"排列", L"Layout"), L"Layout", 0,
                   {t(L"自适应", L"Adaptive"), t(L"横排", L"Row"), t(L"竖排", L"Column"),
                    t(L"瀑布流", L"Masonry"), L"Mission Control"});
            choice(p, t(L"排序", L"Sort"), L"Order", 0,
                   {L"MRU", t(L"按应用", L"By app"), t(L"按标题", L"By title")});
            choice(p, t(L"标题条关闭按钮", L"Title close button"), L"CloseButton", 1,
                   {t(L"隐藏", L"Hide"), t(L"显示", L"Show")});
            choice(p, t(L"应用图标", L"App icons"), L"Icons", 1, {t(L"隐藏", L"Hide"), t(L"显示", L"Show")});
            choice(p, t(L"高亮颜色", L"Accent"), L"Accent", 0, {L"Aqua", L"Iris", L"Peach", L"Mint"});
            slider(p, t(L"间距", L"Spacing"), L"Gap", 20, 8, 80);
            slider(p, t(L"圆角", L"Radius"), L"Radius", 14, 0, 36);
            slider(p, t(L"弹簧速度（0 关闭）", L"Speed (0 disables)"), L"Speed", 28, 0, 50);
            slider(p, t(L"阻尼", L"Damping"), L"Damping", 88, 50, 140);
            slider(p, t(L"飞入距离", L"Travel"), L"Travel", 110, 100, 180);

            auto reset = line();
            button(reset, t(L"重置此视图", L"Reset profile"), [this, s] {
                ContentDialog dialog;
                dialog.XamlRoot(chrome.XamlRoot());
                dialog.RequestedTheme(chrome.RequestedTheme());
                dialog.Title(box_value(hstring(t(L"恢复此视图的默认设置？",L"Restore defaults for this view?"))));
                dialog.PrimaryButtonText(t(L"恢复默认",L"Restore"));
                dialog.CloseButtonText(t(L"取消",L"Cancel"));
                dialog.DefaultButton(ContentDialogButton::Close);
                dialog.PrimaryButtonClick([this,s](auto const&,auto const&){
                    WritePrivateProfileString(s, nullptr, nullptr, ini.c_str());
                    notify();
                    page();
                });
                dialog.ShowAsync();
            });
            p.Children().Append(reset);
        }
        ScrollViewer sv;
        sv.HorizontalContentAlignment(HorizontalAlignment::Stretch);
        if (guide) {
            sv.Content(root);
        } else {
            // Let the presenter take the full viewport. Center only the bounded column.
            Grid viewport;
            viewport.HorizontalAlignment(HorizontalAlignment::Stretch);
            root.HorizontalAlignment(HorizontalAlignment::Stretch);
            viewport.Children().Append(root);
            sv.Content(viewport);
        }
        sv.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
        if (guide) {
            sv.MaxHeight(std::clamp(chrome.ActualHeight() - 230., 180., 540.));
            sv.Width(std::clamp(chrome.ActualWidth() - 132., 300., 676.));
            guide.Content(sv);
        } else
            nav.Content(sv);
        currentExtra = extra;
    }
    Expander currentExtra{nullptr};
    void shell() {
        nav = NavigationView();
        nav.IsSettingsVisible(false);
        nav.HorizontalContentAlignment(HorizontalAlignment::Stretch);
        nav.IsBackButtonVisible(NavigationViewBackButtonVisible::Collapsed);
        chrome = Grid();
        RowDefinition barRow, bodyRow;
        barRow.Height({1, GridUnitType::Auto});
        bodyRow.Height({1, GridUnitType::Star});
        chrome.RowDefinitions().Append(barRow);
        chrome.RowDefinitions().Append(bodyRow);
        TitleBar bar;
        bar.Title(L"TaskViewX");
        bar.Subtitle(t(L"设置", L"Settings"));
        FontIconSource mark;
        mark.Glyph(L"\uE7F4");
        bar.IconSource(mark);
        bar.IsPaneToggleButtonVisible(true);
        bar.PaneToggleRequested([this](auto &&, auto &&) { nav.IsPaneOpen(!nav.IsPaneOpen()); });
        chrome.Children().Append(bar);
        Grid::SetRow(nav, 1);
        chrome.Children().Append(nav);
        nav.IsPaneToggleButtonVisible(false);
        nav.IsTitleBarAutoPaddingEnabled(false);
        nav.OpenPaneLength(224);
        nav.PaneDisplayMode(NavigationViewPaneDisplayMode::Auto);
        nav.ExpandedModeThresholdWidth(820);
        chrome.RequestedTheme(ElementTheme(option(L"General", L"Theme", 0, 0, 2)));
        AutoSuggestBox find;
        find.PlaceholderText(t(L"搜索当前页设置", L"Search this page"));
        find.QueryIcon(SymbolIcon(Symbol::Find));
        nav.AutoSuggestBox(find);
        find.TextChanged([this](AutoSuggestBox const &box, auto &&) {
            auto query = box.Text();
            if (currentExtra)
                currentExtra.IsExpanded(!query.empty());
            for (auto &entry : entries)
                entry.second.Visibility(query.empty() || StrStrIW(entry.first.c_str(), query.c_str())
                                            ? Visibility::Visible
                                            : Visibility::Collapsed);
        });
        LPCWSTR names[] = {t(L"常规", L"General"), t(L"任务概览", L"Overview"), L"Alt + Tab",
                           t(L"触控板", L"Touchpad"), t(L"三指快速切换", L"Quick switch")};
        LPCWSTR glyphs[] = {L"\uE713", L"\uECAA", L"\uE8AB", L"\uE962", L"\uE8CD"};
        for (int i = 0; i < 5; i++) {
            NavigationViewItem item;
            item.Content(box_value(hstring(names[i])));
            item.Tag(box_value(i));
            FontIcon ico;
            ico.Glyph(glyphs[i]);
            item.Icon(ico);
            nav.MenuItems().Append(item);
        }
        nav.SelectedItem(nav.MenuItems().GetAt(sectionId));
        nav.SelectionChanged(
            [this](NavigationView const &sender, NavigationViewSelectionChangedEventArgs const &e) {
                auto item = e.SelectedItem().try_as<NavigationViewItem>();
                if (!item)
                    return;
                int id = unbox_value<int>(item.Tag());
                if (sectionId == id)
                    return;
                sectionId = id;
                sender.AutoSuggestBox().Text(L"");
                page();
            });
        auto updateCaption = [this] {
            auto caption = window.AppWindow().TitleBar();
            bool light = chrome.ActualTheme() == ElementTheme::Light;
            auto foreground =
                light ? Windows::UI::Color{255, 24, 24, 24} : Windows::UI::Color{255, 250, 250, 250};
            caption.ButtonForegroundColor(foreground);
            caption.ButtonHoverForegroundColor(foreground);
            caption.ButtonPressedForegroundColor(foreground);
            foreground.A = 155;
            caption.ButtonInactiveForegroundColor(foreground);
        };
        chrome.ActualThemeChanged([updateCaption](auto &&, auto &&) { updateCaption(); });
        window.Content(chrome);
        updateCaption();
        window.SetTitleBar(bar);
        page();
    }
    void OnLaunched(LaunchActivatedEventArgs const &) {
        try {
            Resources().MergedDictionaries().Append(XamlControlsResources());
            window = Window();
            window.Title(L"TaskViewX Settings");
            window.ExtendsContentIntoTitleBar(true);
            window.SystemBackdrop(Media::MicaBackdrop());
            shell();
            auto aw = window.AppWindow();
            auto icon = exe(L"taskviewx.ico");
            if (GetFileAttributes(icon.c_str()) != INVALID_FILE_ATTRIBUTES)
                aw.SetIcon(icon);
            RECT work{};
            SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0);
            float scale = GetDpiForSystem() / 96.f;
            int w = std::min(int(1000 * scale), int((work.right - work.left) * .85)),
                h = std::min(int(755 * scale), int((work.bottom - work.top) * .90));
            aw.MoveAndResize({(work.left + work.right - w) / 2, (work.top + work.bottom - h) / 2, w, h});
            chrome.Loaded([this](auto &&, auto &&) {
                if (firstCheck)
                    return;
                firstCheck = true;
                if (!option(L"General", L"GuideSeen", 0))
                    chrome.DispatcherQueue().TryEnqueue([this] { showGuide(); });
            });
            window.Activate();
        } catch (hresult_error const &e) {
            MessageBox(nullptr, e.message().c_str(), L"TaskViewX UI", MB_ICONERROR);
            Exit();
        }
    }
};
int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(MddBootstrapInitialize(0x10008, nullptr, {}))) {
        MessageBox(nullptr, L"请安装 Windows App Runtime 1.8 x64。", L"TaskViewX", MB_ICONERROR);
        return 1;
    }
    init_apartment(apartment_type::single_threaded);
    try {
        Application::Start([](auto &&) { make<Settings>(); });
    } catch (hresult_error const &e) {
        MessageBox(nullptr, e.message().c_str(), L"TaskViewX startup", MB_ICONERROR);
        return 2;
    }
    MddBootstrapShutdown();
    return 0;
}
