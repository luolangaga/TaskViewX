// IsWindowArranged tells us about one HWND. Only infer a set when the
// snapped frames tile one work area without competing overlapping candidates.
struct Tile {
    HMONITOR monitor{};
    Box rect{};
};
struct SnapGroup {
    int first{}, count{};
    Box bounds{}, header{};
    std::vector<Tile> tiles;
};
std::vector<SnapGroup> groups;
std::vector<HWND> restoringTiles;
Tile readTile(Item *item) {
    using Arranged = BOOL(WINAPI *)(HWND);
    static auto arranged =
        reinterpret_cast<Arranged>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged"));
    HWND h = item->hwnd;
    if (!arranged || item->desktop != GUID_NULL || IsIconic(h) || IsZoomed(h) || !arranged(h))
        return {};
    DWORD pid{}, cloak{};
    if (GetWindowThreadProcessId(h, &pid) != item->ownerThread || pid != item->ownerPid ||
        !IsWindowVisible(h) || FAILED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof cloak)) || cloak)
        return {};
    auto mon = MonitorFromWindow(h, MONITOR_DEFAULTTONULL);
    MONITORINFO info{sizeof info};
    RECT r{}, clip{};
    if (!mon || !GetMonitorInfo(mon, &info) ||
        FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) ||
        !IntersectRect(&clip, &r, &info.rcWork))
        return {};
    auto a = info.rcWork;
    float width = float(a.right - a.left), height = float(a.bottom - a.top);
    return {mon,
            {(clip.left - a.left) / width, (clip.top - a.top) / height, (clip.right - clip.left) / width,
             (clip.bottom - clip.top) / height}};
}
static bool completeTiles(const std::vector<Tile> &tiles) {
    if (tiles.size() < 2 || tiles.size() > 6)
        return false;
    float coverage = 0;
    for (size_t i = 0; i < tiles.size(); ++i) {
        auto a = tiles[i].rect;
        if (!tiles[i].monitor || tiles[i].monitor != tiles[0].monitor || a.w < .05f || a.h < .05f)
            return false;
        coverage += a.w * a.h;
        for (size_t j = 0; j < i; ++j) {
            auto b = tiles[j].rect;
            if (std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x) > .005f &&
                std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y) > .005f)
                return false;
        }
    }
    return coverage > .965f && coverage < 1.025f;
}
void collectGroups() {
    groups.clear();
    std::map<HMONITOR, std::vector<Tile>> screens;
    std::vector<Tile> tiles;
    for (auto q : shown) {
        auto a = readTile(q);
        tiles.push_back(a);
        if (a.monitor)
            screens[a.monitor].push_back(a);
    }
    std::vector<Item *> ordered;
    for (size_t i = 0; i < shown.size(); ++i) {
        auto mon = tiles[i].monitor;
        if (mon && screens[mon].empty())
            continue;
        SnapGroup group{};
        group.first = int(ordered.size());
        if (mon && completeTiles(screens[mon])) {
            group.tiles = std::move(screens[mon]);
            screens[mon].clear();
            for (size_t j = i; j < shown.size(); ++j)
                if (tiles[j].monitor == mon)
                    ordered.push_back(shown[j]);
        } else
            ordered.push_back(shown[i]);
        group.count = int(ordered.size()) - group.first;
        groups.push_back(std::move(group));
    }
    if (ordered.size() == groups.size())
        groups.clear();
    else
        shown = std::move(ordered);
}
void selectTiles(const SnapGroup &group) {
    if (group.count < 2 || group.first + group.count > int(shown.size()))
        return;
    std::vector<Tile> live;
    for (int i = 0; i < group.count; ++i)
        live.push_back(readTile(shown[group.first + i]));
    if (!completeTiles(live))
        return;
    for (int i = 0; i < group.count; ++i) {
        auto a = live[i], b = group.tiles[i];
        if (a.monitor != b.monitor || fabs(a.rect.x - b.rect.x) + fabs(a.rect.y - b.rect.y) +
                                              fabs(a.rect.w - b.rect.w) + fabs(a.rect.h - b.rect.h) >
                                          .01f)
            return;
    }
    selected = group.first;
    restoringTiles.clear();
    for (int i = group.count - 1; i >= 0; --i) {
        HWND h = shown[group.first + i]->hwnd;
        restoringTiles.push_back(h);
        if (i)
            SetWindowPos(h, HWND_TOP, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS | SWP_NOOWNERZORDER);
    }
    close(true);
}
void arrangeGroups(float left, float top, float width, float height) {
    int n = int(groups.size());
    int columns = std::clamp(int(std::round(std::sqrt(n * width / (1.45f * height)))), 1, n);
    int rows = (n + columns - 1) / columns;
    float cw = width / columns, ch = height / rows;
    float gap = std::min({style.gap * k, cw * .12f, ch * .12f});
    for (int i = 0; i < n; ++i) {
        auto &g = groups[i];
        int row = i / columns, cols = std::min(columns, n - row * columns);
        g.bounds = {left + (columns - cols) * cw * .5f + (i % columns) * cw + gap * .5f,
                    top + row * ch + gap * .5f, cw - gap, ch - gap};
        auto r = g.bounds;
        float head = g.count > 1 ? std::min(36 * k, r.h * .22f) : 0;
        if (g.count > 1) {
            // Size the common canvas once. Keep the interior edges on shared dividers,
            // even when the available card slot is wider than the source monitor.
            MONITORINFO mi{sizeof mi};
            if (GetMonitorInfo(g.tiles.front().monitor, &mi)) {
                auto work = mi.rcWork;
                float aspect = float(work.right - work.left) / std::max(1L, work.bottom - work.top);
                float caption = style.titles ? std::min(36 * k, (r.h - head) * .33f) : 0;
                float inset = std::min({6 * k, r.w * .05f, r.h * .05f});
                float fitWidth = std::min(r.w - 2 * inset, (r.h - head - caption - 2 * inset) * aspect);
                float fitHeight = fitWidth / aspect;
                float newWidth = fitWidth + 2 * inset, newHeight = fitHeight + 2 * inset + head + caption;
                r.x += (r.w - newWidth) * .5f;
                r.y += (r.h - newHeight) * .5f;
                r.w = newWidth;
                r.h = newHeight;
                g.bounds = r;
            }
        }
        g.header = {r.x, r.y, r.w, head};
        for (int j = 0; j < g.count; ++j) {
            auto q = shown[g.first + j];
            auto z = g.count > 1 ? g.tiles[j].rect : Box{0, 0, 1, 1};
            float cellW = r.w * z.w, cellH = (r.h - head) * z.h;
            float pad = std::min({6 * k, cellW * .08f, cellH * .08f});
            float title = style.titles ? std::min(36 * k, cellH * .33f) : 0;
            float h = std::min(cellH - title - 2 * pad, (cellW - 2 * pad) / q->ratio),
                  cardWidth = h * q->ratio;
            float cx = r.x + r.w * z.x + cellW * .5f;
            float cy = r.y + head + (r.h - head) * z.y + cellH * .5f + (style.above() ? .5f : -.5f) * title;
            if (g.count > 1) {
                float halfGap = std::min({3.5f * k, cellW * .08f, cellH * .08f});
                if (z.x < .012f && z.x + z.w < .988f)
                    cx = r.x + r.w * (z.x + z.w) - halfGap - cardWidth * .5f;
                if (z.x > .012f && z.x + z.w > .988f)
                    cx = r.x + r.w * z.x + halfGap + cardWidth * .5f;
                if (z.y < .012f && z.y + z.h < .988f)
                    cy = r.y + head + (r.h - head) * (z.y + z.h) - halfGap - h * .5f -
                         (style.above() ? 0 : title);
                if (z.y > .012f && z.y + z.h > .988f)
                    cy = r.y + head + (r.h - head) * z.y + halfGap + h * .5f + (style.above() ? title : 0);
            }
            q->prior = q->content;
            q->to = {cx - cardWidth * .5f, cy - h * .5f, cardWidth, h};
            if (!q->prior.w)
                q->prior = q->to;
        }
    }
}
void drawGroups(float p, UINT color) {
    float opacity = std::clamp((p - .52f) / .48f, 0.f, 1.f);
    if (!opacity)
        return;
    for (auto &group : groups) {
        if (group.count < 2)
            continue;
        auto b = group.bounds;
        b.y -= scroll.p;
        bool hot = selected >= group.first && selected < group.first + group.count;
        b.y += 12 * k * (1 - opacity);
        gpu.box(b, 14 * k, surface(), .68f * opacity);
        if (style.cards && style.layout != 4)
            gpu.box(b, 14 * k, hot ? color : 0xffffff, (hot ? .72f : .25f) * opacity, k);
        float size = std::min(20 * k, group.header.h * .62f);
        float x = b.x + 12 * k, y = b.y + (group.header.h - size) * .5f;
        for (auto &a : group.tiles) {
            auto z = a.rect;
            gpu.box({x + size * z.x, y + size * z.y, std::max(1.f, size * z.w - k),
                     std::max(1.f, size * z.h - k)},
                    k, color, opacity);
        }
        if (group.header.h >= 20 * k && b.w > 85 * k)
            gpu.label(snapTitle + std::to_wstring(group.count),
                      {x + size + 8 * k, b.y, b.w - size - 28 * k, group.header.h}, opacity, false,
                      inkColor());
    }
}
wstring snapTitle;
