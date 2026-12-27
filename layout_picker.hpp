struct Tile {
    bool desk;
    int i;
    Button button;
    Border frame;
    Canvas art;
};
std::vector<Tile> illustrations;
void refreshArt() {
    auto s = section();
    int cap = captionStyle(s), desk = desktopStyle(s), bar = option(s, L"Bottom", 1),
        below = captionBottom(s);
    for (auto &[d, i, b, f, c] : illustrations) {
        int chosen = d ? desk : cap, pos = d ? bar : below;
        bool position = i >= 4;
        bool selected = position ? i - 4 == pos : i == chosen;
        f.BorderThickness(selected ? Thickness{2, 2, 2, 2} : Thickness{0, 0, 0, 0});
        b.IsEnabled(!position || chosen != 3);
        c.Children().Clear();
        auto rect = [&](double x, double y, double w, double h, double radius, unsigned rgb) {
            Border r;
            r.Width(w);
            r.Height(h);
            r.CornerRadius({radius, radius, radius, radius});
            r.Background(
                Media::SolidColorBrush(Windows::UI::Color{255, BYTE(rgb >> 16), BYTE(rgb >> 8), BYTE(rgb)}));
            Canvas::SetLeft(r, x);
            Canvas::SetTop(r, y);
            c.Children().Append(r);
        };
        constexpr unsigned blue = 0x71d2ff, panel = 0x1b263b, pale = 0xe0ecfa;
        if (position) {
            rect(0, 0, 23, 17, 3, 0x445771);
            rect(3, i == 4 ? 2 : 11, 17, 4, 1.5, blue);
            continue;
        }
        rect(0, 0, 128, 68, 6, 0x283950);
        if (!d) {
            double y = i == 3 ? 10 : pos ? 6 : 21, h = i == 3 ? 48 : 41;
            rect(20, y, 88, h, 4, 0x728fb7);
            rect(24, y + 4, 80, h - 8, 2, 0x425e84);
            rect(29, y + 10, 21, h - 20, 2, 0x80a4c5);
            rect(55, y + 10, 40, 4, 2, pale);
            rect(55, y + 18, 29, 3, 1, 0x96b9dd);
            if (i != 3) {
                double a = i == 1 ? (pos ? 46 : 8) : (pos ? 50 : 5);
                if (i != 2)
                    rect(20, a, 88, 14, i == 0 ? 7 : 2, panel);
                rect(26, a + 3, 8, 8, 2, blue);
                rect(39, a + 5, 41, 4, 2, pale);
                rect(95, a + 5, 5, 5, 2.5, 0xa7b8d2);
            }
        } else {
            double y = i == 3 ? 15 : pos ? 7 : i == 1 ? 32 : 26;
            for (int j = 0; j < 3; j++) {
                double x = 10 + j * 37;
                rect(x, y + (j == 1 ? 0 : 4), 33, 26, 3, j == 1 ? 0x779acb : 0x536f95);
                rect(x + 4, y + (j == 1 ? 4 : 8), 25, 3, 1, pale);
            }
            if (i < 3) {
                double a = pos ? (i == 1 ? 40 : 46) : 5;
                rect(12, a, 104, i == 1 ? 23 : 17, 5, panel);
                for (int j = 0; j < 3; j++) {
                    double x = 16 + j * 33;
                    if (i == 1) {
                        rect(x, a + 3, 30, 17, 2, j == 0 ? blue : 0x667c9d);
                        rect(x + 4, a + 6, 16, 10, 1, 0x385173);
                        rect(x + 12, a + 9, 13, 8, 1, 0xc3d9ed);
                    } else {
                        if (!j)
                            rect(x, a + (i == 0 ? 2 : 12), 30, i == 0 ? 13 : 2, i == 0 ? 4 : 1,
                                 i == 0 ? 0x29688e : blue);
                        rect(x + 6, a + 7, 18, 3, 1, j ? 0x9aafcb : pale);
                    }
                }
            }
        }
        if (selected) {
            rect(111, 3, 14, 14, 7, blue);
            rect(115, 7, 6, 6, 3, panel);
        }
    }
}
void layoutPicker(bool desk) {
    Border host;
    StackPanel panel;
    panel.Spacing(7);
    panel.Margin({0, 12, 0, 0});
    host.Child(panel);
    Grid head;
    auto heading = desk ? t(L"虚拟桌面栏", L"Desktop bar") : t(L"窗口标题条", L"Window title");
    auto title = text(heading, 15);
    title.FontWeight({600});
    head.Children().Append(title);
    auto positions = line();
    positions.HorizontalAlignment(HorizontalAlignment::Right);
    head.Children().Append(positions);
    panel.Children().Append(head);
    Grid grid;
    grid.ColumnSpacing(8);
    wstring search = wstring(heading) + t(L" 样式 位置 上方 下方", L" style position above below");
    LPCWSTR captions[] = {t(L"胶囊", L"Pill"), t(L"一体式", L"Attached"), t(L"无底色", L"Plain"),
                          t(L"隐藏", L"Hidden")};
    LPCWSTR bars[] = {t(L"分段按钮", L"Segments"), t(L"缩略图", L"Previews"), t(L"下划线", L"Underline"),
                      t(L"隐藏", L"Hidden")};
    for (int i = 0; i < 6; i++) {
        bool pos = i >= 4;
        auto label =
            pos ? (i == 4 ? t(L"上方", L"Above") : t(L"下方", L"Below")) : (desk ? bars[i] : captions[i]);
        search += L" ";
        search += label;
        auto frame =
            Markup::XamlReader::Load(
                LR"(<Border xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" CornerRadius="7" BorderBrush="{ThemeResource AccentFillColorDefaultBrush}"/>)")
                .as<Border>();
        Button b;
        b.HorizontalAlignment(HorizontalAlignment::Stretch);
        b.HorizontalContentAlignment(HorizontalAlignment::Center);
        b.CornerRadius({5, 5, 5, 5});
        b.Padding(pos ? Thickness{9, 4, 9, 4} : Thickness{4, 6, 4, 6});
        StackPanel content;
        content.Spacing(6);
        Canvas c;
        c.Width(pos ? 23 : 128);
        c.Height(pos ? 17 : 68);
        Viewbox view;
        view.Child(c);
        view.MaxHeight(pos ? 17 : 68);
        view.MaxWidth(pos ? 23 : 128);
        if (pos)
            content.Orientation(Orientation::Horizontal);
        content.Children().Append(view);
        auto name = text(label, 13);
        name.HorizontalAlignment(HorizontalAlignment::Center);
        content.Children().Append(name);
        b.Content(content);
        auto s = section();
        b.Click([this, s, desk, i, pos](auto &&, auto &&) {
            preserveLayout(s);
            save(s, pos ? (desk ? L"Bottom" : L"CaptionBottom") : (desk ? L"DesktopStyle" : L"CaptionStyle"),
                 pos ? i - 4 : i);
            refreshArt();
            notify();
        });
        frame.Child(b);
        frame.Height(pos ? 36 : 112);
        if (pos)
            positions.Children().Append(frame);
        else {
            ColumnDefinition col;
            col.Width({1, GridUnitType::Star});
            grid.ColumnDefinitions().Append(col);
            Grid::SetColumn(frame, i);
            grid.Children().Append(frame);
        }
        illustrations.push_back({desk, i, b, frame, c});
    }
    panel.Children().Append(grid);
    root.Children().Append(host);
    entries.emplace_back(search, host);
}
