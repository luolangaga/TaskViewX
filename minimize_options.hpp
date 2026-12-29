void minimizeOptions(StackPanel const &p) {
    ComboBox styles;
    styles.Width(225);
    styles.Items().Append(box_value(hstring(t(L"Windows 默认", L"Windows default"))));
    styles.Items().Append(box_value(hstring(t(L"macOS \u795e\u706f\u6548\u679c\uff08\u5b9e\u9a8c\u6027\uff09", L"macOS Genie (Experimental)"))));
    styles.SelectedIndex(genieEnabled() ? 1 : 0);
    row(p, t(L"最小化与还原动画", L"Minimize and restore"), styles);
    styles.SelectionChanged([this](auto const &sender, auto const &) {
        int i = sender.template as<ComboBox>().SelectedIndex();
        if (i < 0)
            return;
        save(L"General", L"MinimizeStyle", i ? genieStyle : 0);
        save(L"General", L"MinimizeMotion", i);
        notify();
        if (!guide)
            page();
    });
    if (guide || !genieEnabled())
        return;
    slider(p, t(L"最小化时长（毫秒）", L"Minimize duration (ms)"), L"MinimizeMs", 320, 120, 750, true);
    auto warning = text(t(L"\u5b9e\u9a8c\u6027\u6548\u679c\uff1a\u90e8\u5206\u7a97\u53e3\u53ef\u80fd\u4f7f\u7528 Windows \u539f\u751f\u8fc7\u6e21\u3002\u5982\u51fa\u73b0\u95ee\u9898\uff0c\u8bf7\u5207\u56de Windows \u9ed8\u8ba4\u3002",
                          L"Experimental: some windows use native Windows transitions. Switch to Windows default if issues occur."), 12);
    warning.Margin({4, 5, 0, 5});
    warning.Opacity(.75);
    p.Children().Append(warning);
    auto controls = line();
    auto scene =
        Markup::XamlReader::Load(
            LR"(<Canvas xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Width="160" Height="72" Background="{ThemeResource ControlFillColorSecondaryBrush}">
          <Border Width="72" Height="48" Canvas.Left="10" Canvas.Top="6" CornerRadius="5" Background="{ThemeResource AccentFillColorDefaultBrush}">
            <Border Background="#D9FFFFFF" Margin="3,12,3,3" CornerRadius="2"/>
          </Border>
          <Border Canvas.Left="5" Canvas.Top="62" Width="150" Height="7" CornerRadius="3" Background="{ThemeResource ControlStrongFillColorDefaultBrush}"/>
        </Canvas>)")
            .as<Canvas>();
    auto sample = scene.Children().GetAt(0).as<Border>();
    controls.Children().Append(scene);
    Shapes::Polygon funnel;
    funnel.Fill(sample.Background());
    scene.Children().Append(funnel);
    auto play = [sample, funnel] {
        int ms = option(L"General", L"MinimizeMs", 320, 120, 750);
        DispatcherTimer timer;
        timer.Interval(10ms);
        auto stamp = GetTickCount64();
        sample.Tag(box_value(stamp));
        timer.Tick([sample, funnel, stamp, ms](auto const &sender, auto const &) {
            auto run = sender.template as<DispatcherTimer>();
            auto age = GetTickCount64() - stamp;
            if (!sample.IsLoaded() || unbox_value<uint64_t>(sample.Tag()) != stamp) {
                run.Stop();
                return;
            }
            float t = float(age) / ms;
            if (age > ms + 140ull) {
                run.Stop();
                t = 0;
            }
            if (t > 0) {
                Funnel f(t);
                Media::PointCollection points;
                for (int i = 0; i <= 49; ++i) {
                    float v = (i <= 24 ? i : 49 - i) / 24.f;
                    float p = f.pinch(v);
                    points.Append(
                        {std::lerp(i <= 24 ? 10.f : 82.f, i <= 24 ? 78.f : 82.f, p), f.edge(v, 6, 54, 65)});
                }
                points.Append({10, f.edge(0, 6, 54, 65)});
                funnel.Points(points);
                funnel.Opacity(f.opacity);
                sample.Opacity(0);
                return;
            }
            funnel.Opacity(0);
            sample.Opacity(1);
        });
        timer.Start();
    };
    button(controls, t(L"预览", L"Preview"), play);
    row(p, t(L"动画预览", L"Animation preview"), controls);
}
