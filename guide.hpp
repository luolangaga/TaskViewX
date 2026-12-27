// The guide reuses the live settings pages. Switching steps never writes defaults.
ContentDialog guide{nullptr};
int step = 0, previousPage = 0;
bool firstCheck = false;
DispatcherTimer poll{nullptr};
InfoBar statusCard{nullptr};
ULONGLONG startingUntil = 0;
int lastStatus = -1;
int takeoverState() {
    auto h = FindWindow(engine, nullptr);
    if (!h)
        return 0;
    DWORD_PTR value{};
    if (!SendMessageTimeout(h, controllerStatus, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 60, &value) ||
        !(value & 4))
        return -1;
    return int(value & 3);
}
void stopPolling() {
    if (poll) {
        poll.Stop();
        poll = nullptr;
    }
    statusCard = nullptr;
}
void updateTakeover() {
    if (!guide || step || !statusCard)
        return;
    int state = takeoverState();
    bool active = state >= 0 && (state & 1);
    bool starting = !active && GetTickCount64() < startingUntil;
    if (active)
        startingUntil = 0;
    int key = starting ? 9 : state;
    if (lastStatus == key)
        return;
    lastStatus = key;
    statusCard.Severity(active     ? InfoBarSeverity::Success
                        : starting ? InfoBarSeverity::Informational
                                   : InfoBarSeverity::Warning);
    statusCard.Title(starting    ? t(L"正在启用接管…", L"Enabling shortcuts…")
                     : active    ? t(L"快捷键接管已启用", L"Shortcut takeover is on")
                     : state < 0 ? t(L"暂时无法确认接管状态", L"Could not verify shortcut status")
                                 : t(L"尚未启用接管，快捷键仍由 Windows 处理",
                                     L"Not enabled. Windows still handles shortcuts."));
    statusCard.Message(
        active ? (state & 2 ? t(L"Win + Tab、Alt + Tab 和触控板手势均已接管。",
                                L"Win + Tab, Alt + Tab and touchpad gestures are enabled.")
                            : t(L"按 Win + Tab 或 Alt + Tab 即可使用 TaskViewX。触控板手势需要单独开启。",
                                L"Press Win + Tab or Alt + Tab to use TaskViewX. Gestures are separate."))
               : t(L"必须开启接管，Win + Tab 和 Alt + Tab 才会打开 TaskViewX。只打开设置或预览不会生效。",
                   L"Enable takeover to use TaskViewX with Win + Tab and Alt + Tab. Opening settings or "
                   L"previews alone does not enable it."));
    guide.IsPrimaryButtonEnabled(!starting);
    guide.PrimaryButtonText(active     ? t(L"下一步", L"Next")
                            : starting ? t(L"正在启用…", L"Enabling…")
                                       : t(L"立即启用接管", L"Enable takeover"));
    guide.SecondaryButtonText(active ? L"" : t(L"暂不启用", L"Not now"));
}
void touchOption(bool first) {
    TOUCHPAD_PARAMETERS_V1 pad{1};
    SystemParametersInfo(0xae, sizeof pad, &pad, 0);
    if (!first)
        group(pad.touchpadPresent ? t(L"精确式触摸板", L"Precision touchpad")
                                  : t(L"未检测到触控板", L"No touchpad detected"));
    ToggleSwitch touch;
    touch.IsEnabled(pad.touchpadPresent && pad.touchpadActive && pad.maxSupportedContacts >= 4);
    touch.IsOn(option(L"General", L"Pad", 0));
    touch.Toggled([this](auto &&sender, auto &&) {
        auto c = sender.template as<ToggleSwitch>();
        bool on = c.IsOn();
        if (on &&
            MessageBox(nullptr,
                       t(L"启用后，三指和四指滑动由 TaskViewX 接管。退出时会恢复 Windows 手势。现在启用吗？",
                         L"Let TaskViewX handle three- and four-finger swipes? Windows gestures will be "
                         L"restored on exit."),
                       L"TaskViewX", MB_YESNO | MB_DEFBUTTON2) != IDYES) {
            c.IsOn(false);
            return;
        }
        save(L"General", L"Pad", on);
        if (on)
            run(L"--enable");
        else
            notify();
    });
    row(root, t(L"触控板手势接管", L"Touchpad gesture takeover"), touch);
}
void guideHeader() {
    LPCWSTR titles[] = {t(L"第一步 · 启用 TaskViewX 接管", L"Enable TaskViewX takeover"),
                        t(L"设置任务概览", L"Set up the overview"),
                        t(L"设置 Alt + Tab", L"Customize Alt + Tab"),
                        t(L"试试触控板手势", L"Explore gestures"),
                        t(L"调整三指快速切换", L"Tune quick switching"),
                        t(L"登录启动与恢复", L"Startup and recovery")};
    guide.IsPrimaryButtonEnabled(true);
    guide.Title(box_value(hstring(titles[step])));
    guide.PrimaryButtonText(step == 5 ? t(L"完成", L"Finish") : t(L"下一步", L"Next"));
    guide.SecondaryButtonText(step ? t(L"上一步", L"Back") : L"");
    guide.CloseButtonText(t(L"跳过引导", L"Skip setup"));
    guide.RequestedTheme(chrome.RequestedTheme());
    auto progress = line();
    auto count = text((std::to_wstring(step + 1) + L" / 6").c_str(), 13);
    count.FontWeight({600});
    progress.Children().Append(count);
    ProgressBar bar;
    bar.Maximum(6);
    bar.Value(step + 1);
    bar.Width(176);
    bar.VerticalAlignment(VerticalAlignment::Center);
    progress.Children().Append(bar);
    root.Children().Append(progress);
    if (!step) {
        statusCard = InfoBar();
        statusCard.IsClosable(false);
        statusCard.IsOpen(true);
        statusCard.Margin({0, 10, 0, 5});
        root.Children().Append(statusCard);
        lastStatus = -2;
        updateTakeover();
        poll = DispatcherTimer();
        poll.Interval(std::chrono::milliseconds(700));
        poll.Tick([this](auto &&, auto &&) { updateTakeover(); });
        poll.Start();
        touchOption(true);
    }
    LPCWSTR directions[] = {
        t(L"接管后可在“常规”中恢复 Windows。设置即时保存，跳过引导不会撤销更改。",
          L"Restore Windows from General at any time. Changes are saved immediately, even if you skip."),
        t(L"按 Win + Tab 看到的就是这个视图。点选示意图，再选上方或下方。点击预览动画查看真实窗口。",
          L"This view opens with Win + Tab. Pick a diagram and a position, then preview your windows."),
        t(L"按住 Alt，轻按 Tab 选择窗口，松开 Alt 确认。这一页可以与任务概览完全不同。",
          L"Hold Alt and tap Tab to choose a window. Release Alt to switch. These settings are independent "
          L"of the overview."),
        t(L"启用后，三指上滑看概览，四指横滑换桌面。可以停住再反向滑动。没有触控板也可以继续。",
          L"Once enabled, swipe up with three fingers for the overview and sideways with four to switch "
          L"desktops. You can continue without a touchpad."),
        t(L"三指左右滑动选窗口，松手切换。到边缘后继续滑动并停住才会自动滚动。往回滑一点即可停止。",
          L"Swipe sideways with three fingers to choose a window. Push past the edge and hold to scroll. "
          L"Move back slightly to stop."),
        t(L"想用 TaskViewX 接管 Alt + Tab 和 Win + "
          L"Tab，请点启用。登录后启动可单独开启。需要切回系统时，点恢复 Windows，或按 Ctrl + Alt + Shift + "
          L"Esc 紧急退出。完成不会额外开启任何功能。",
          L"Choose Enable to take over Alt + Tab and Win + Tab. Sign-in startup is optional. Restore Windows "
          L"or press Ctrl + Alt + Shift + Esc to exit. Finish does not turn on extra features.")};
    auto note = text(directions[step]);
    note.Opacity(.85);
    note.Margin({0, 7, 0, 8});
    root.Children().Append(note);
}
void showGuide() {
    if (guide || !chrome.XamlRoot())
        return;
    previousPage = sectionId;
    step = 0;
    sectionId = 0;
    guide = ContentDialog();
    guide.XamlRoot(chrome.XamlRoot());
    guide.Resources().Insert(box_value(L"ContentDialogMaxWidth"), box_value(768.0));
    guide.DefaultButton(ContentDialogButton::Primary);
    guide.PrimaryButtonClick([this](auto const &, ContentDialogButtonClickEventArgs const &args) {
        if (step == 5)
            return;
        if (!step && lastStatus != 1 && lastStatus != 3) {
            args.Cancel(true);
            startingUntil = GetTickCount64() + 4500;
            run(L"--enable");
            updateTakeover();
            return;
        }
        args.Cancel(true);
        ++step;
        sectionId = step == 5 ? 0 : step;
        page();
    });
    guide.SecondaryButtonClick([this](auto const &, ContentDialogButtonClickEventArgs const &args) {
        args.Cancel(true);
        if (!step) {
            step = 1;
            sectionId = 1;
            page();
        } else {
            --step;
            sectionId = step;
            page();
        }
    });
    guide.Closed([this](auto const &, ContentDialogClosedEventArgs const &) {
        stopPolling();
        save(L"General", L"GuideSeen", 1);
        guide = nullptr;
        sectionId = previousPage;
        chrome.DispatcherQueue().TryEnqueue([this] { shell(); });
    });
    page();
    guide.ShowAsync();
}
