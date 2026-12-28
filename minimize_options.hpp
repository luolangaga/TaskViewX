void minimizeOptions(StackPanel const &p) {
    ComboBox styles;
    styles.Width(225);
    styles.Items().Append(box_value(hstring(t(L"Windows 默认", L"Windows default"))));
    styles.Items().Append(box_value(hstring(t(L"macOS 神奇效果", L"macOS Genie"))));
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
