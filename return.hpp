// Included in Overview. Each desktop remembers only windows hidden by this gesture.
struct Recall {
    HWND hwnd;
    DWORD pid;
    bool maximized;
    Box rect;
    bool focused = false;
    bool valid() const {
        DWORD actual{};
        return GetWindowThreadProcessId(hwnd, &actual) && pid == actual && IsWindowVisible(hwnd);
    }
};
struct Group {
    GUID id;
    std::vector<Recall> list;
};
std::vector<Group> histories;
std::vector<Recall> transition;
GUID returnId{};
bool returning = false, restoreMode = false;
Spring retreat{};
float retreatOrigin = 0;
int handoff = 0;
Clock::time_point handoffTime{};
int settledSamples = 0;
HWND restoreForeground{}, restoreTarget{};
unsigned orderCorrections{};
Group &history(GUID id) {
    for (auto &group : histories)
        if (group.id == id)
            return group;
    histories.push_back({id, {}});
    return histories.back();
}
std::unique_ptr<Item> desktopSurface;
RECT desktopCrop{};
void bindDesktop() {
    desktopSurface.reset();
    HWND shellWindow = GetShellWindow();
    if (!shellWindow)
        return;
    HWND source = shellWindow;
    if (!FindWindowEx(source, nullptr, L"SHELLDLL_DefView", nullptr)) {
        for (HWND child = nullptr; (child = FindWindowEx(nullptr, child, L"WorkerW", nullptr));)
            if (FindWindowEx(child, nullptr, L"SHELLDLL_DefView", nullptr)) {
                source = child;
                break;
            }
    }
    RECT r{};
    if (!GetWindowRect(source, &r))
        return;
    auto item = std::make_unique<Item>();
    item->hwnd = source;
    item->raise(w);
    if (!item->thumb)
        return;
    desktopCrop = monitor.rcWork;
    OffsetRect(&desktopCrop, -r.left, -r.top);
    desktopSurface = std::move(item);
}
bool startReturn(bool up) {
    if (visible)
        return false;
    if (!prepared)
        warm();
    auto ids = shell.ids;
    int previous = shell.current;
    if (FAILED(shell.sync()) || shell.current < 0)
        return false;
    if (previous != shell.current || ids != shell.ids)
        enumerate();
    returnId = shell.ids[shell.current];
    auto &memory = history(returnId).list;
    transition.clear();
    for (auto &item : items) {
        HWND h = item->hwnd;
        if (!IsWindowVisible(h) || IsIconic(h))
            continue;
        DWORD pid{}, cloak{};
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof cloak);
        RECT r{};
        if (cloak || !GetWindowRect(h, &r) || !GetWindowThreadProcessId(h, &pid))
            continue;
        auto m = monitor.rcWork;
        transition.push_back({h,
                              pid,
                              IsZoomed(h) != FALSE,
                              {float(r.left - m.left), float(r.top - m.top), float(r.right - r.left),
                               float(r.bottom - r.top)}});
    }
    if (!up) {
        auto foreground = GetForegroundWindow();
        for (auto &a : transition)
            a.focused = a.hwnd == foreground;
        // MRU order is not necessarily the visible stacking order (especially pinned windows).
        std::map<HWND, int> rank;
        int index = 0;
        for (HWND h = GetTopWindow(nullptr); h && index < 8192; h = GetWindow(h, GW_HWNDNEXT))
            rank.emplace(h, index++);
        std::stable_sort(transition.begin(), transition.end(), [&](auto &a, auto &b) {
            auto pos = [&](HWND h) {
                auto it = rank.find(h);
                return it == rank.end() ? index : it->second;
            };
            return pos(a.hwnd) < pos(b.hwnd);
        });
    }
    if (up) {
        // An application opened since Show Desktop should get normal overview semantics.
        if (!transition.empty()) {
            memory.clear();
            return false;
        }
        for (auto &a : memory) {
            if (a.valid() && IsIconic(a.hwnd) &&
                std::any_of(items.begin(), items.end(), [&](auto &q) { return q->hwnd == a.hwnd; }))
                transition.push_back(a);
        }
    }
    if (transition.empty())
        return false;
    auto primary = std::find_if(transition.begin(), transition.end(), [](auto &a) { return a.focused; });
    restoreTarget = primary == transition.end() ? transition.front().hwnd : primary->hwnd;
    orderCorrections = 0;
    bindDesktop();
    for (auto it = transition.rbegin(); it != transition.rend(); ++it)
        for (auto &q : items)
            if (q->hwnd == it->hwnd) {
                q->from = it->rect;
                q->raise(w);
                shown.push_back(q.get());
            }
    gpu.picture(shell.walls[shell.current], gpu.width);
    backdrop(w, 0);
    previousMaterial = 0;
    restoreMode = up;
    prepared = false;
    visible = dragging = returning = true;
    gesture = 1;
    retreat = {};
    retreatOrigin = 0;
    handoff = 0;
    settledSamples = 0;
    activate = nullptr;
    desktopGoal = -1;
    last = Clock::now();
    return true;
}
void returnMotion(float d, float speed, bool end, bool once) {
    if (!dragging)
        return;
    float direction = restoreMode ? 1.f : -1.f;
    float pos = std::clamp(retreatOrigin + direction * d, 0.f, 1.f);
    if (!once)
        retreat.p = pos;
    if (once || end) {
        retreat.v = once ? 0.f : std::clamp(direction * speed, -4.f, 4.f);
        retreat.target = (once || (pos > .08f && pos + .10f * retreat.v > .38f)) ? 1.f : 0.f;
        last = Clock::now();
        dragging = false;
    }
    queue();
}
void applyReturn() {
    if (FAILED(shell.sync()) || shell.current < 0 || shell.ids[shell.current] != returnId) {
        hide();
        return;
    }
    auto &memory = history(returnId).list;
    restoreForeground = GetForegroundWindow();
    memory.clear();
    for (auto it = transition.rbegin(); it != transition.rend(); ++it) {
        auto &a = *it;
        if (!a.valid())
            continue;
        BOOL current = TRUE;
        if (shell.api && SUCCEEDED(shell.api->IsWindowOnCurrentVirtualDesktop(a.hwnd, &current)) && !current)
            continue;
        if (restoreMode) {
            if (IsIconic(a.hwnd))
                ShowWindowAsync(a.hwnd, a.hwnd == restoreTarget
                                            ? (a.maximized ? SW_SHOWMAXIMIZED : SW_RESTORE)
                                            : SW_SHOWNOACTIVATE);
        } else if (!IsIconic(a.hwnd) && ShowWindowAsync(a.hwnd, SW_SHOWMINNOACTIVE))
            memory.push_back(a);
    }
    std::reverse(memory.begin(), memory.end());
    // Restore requests are asynchronous. Preserve the original top window only
    // if the foreground still belongs to this restoration.
    handoff = 1;
    handoffTime = Clock::now();
}
void checkReturn() {
    if (!returning || handoff <= 0) {
        KillTimer(w, 51);
        return;
    }
    bool busy = false;
    for (auto &a : transition)
        if (a.valid() && !!IsIconic(a.hwnd) == restoreMode) {
            busy = true;
            break;
        }
    settledSamples = busy ? 0 : settledSamples + 1;
    if (restoreMode && settledSamples == 1 && !transition.empty()) {
        HWND current = GetForegroundWindow();
        if (current == restoreForeground || !current ||
            std::any_of(transition.begin(), transition.end(), [&](auto &a) { return a.hwnd == current; })) {
            // Only correct inverted pairs. Never raise a whole stack above unrelated applications.
            std::map<HWND, int> order;
            int rank = 0;
            for (HWND h = GetTopWindow(nullptr); h && rank < 8192; h = GetWindow(h, GW_HWNDNEXT))
                order.emplace(h, rank++);
            HWND previous = nullptr;
            bool canFocus = false;
            for (auto &a : transition) {
                DWORD cloak{};
                if (!a.valid() || IsIconic(a.hwnd) || !order.contains(a.hwnd) ||
                    FAILED(DwmGetWindowAttribute(a.hwnd, DWMWA_CLOAKED, &cloak, sizeof cloak)) || cloak)
                    continue;
                if (a.hwnd == restoreTarget)
                    canFocus = true;
                if (previous && order[a.hwnd] < order[previous] &&
                    !((GetWindowLong(a.hwnd, GWL_EXSTYLE) ^ GetWindowLong(previous, GWL_EXSTYLE)) &
                      WS_EX_TOPMOST)) {
                    SetWindowPos(a.hwnd, previous, 0, 0, 0, 0,
                                 SWP_ASYNCWINDOWPOS | SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                                     SWP_NOOWNERZORDER);
                    ++orderCorrections;
                }
                previous = a.hwnd;
            }
            if (canFocus && current != restoreTarget && GetForegroundWindow() == current)
                SetForegroundWindow(restoreTarget);
        }
    }
    float elapsed = std::chrono::duration<float>(Clock::now() - handoffTime).count();
    // Keep a fully opaque final composition during the native minimize/restore.
    // Fading overlapping layers separately exposes the wallpaper between them.
    if ((settledSamples >= 3 && elapsed > .26f) || elapsed > .62f) {
        hide();
    }
}
void renderReturn(float dt) {
    if (handoff > 0)
        return;
    if (!dragging) {
        retreat.step(dt, 34, 1.f);
        if (std::abs(retreat.p - retreat.target) < .005f) {
            if (!retreat.target) {
                hide();
                return;
            }
            retreat.p = 1;
            handoff = -1;
        }
        queue();
    }
    float p = std::clamp(restoreMode ? 1 - retreat.p : retreat.p, 0.f, 1.f);
    auto &g = gpu;
    g.ctx->BeginDraw();
    constexpr float alpha = 1.f;
    auto wallpaper = g.picture(shell.walls[shell.current], g.width);
    g.ctx->Clear(ColorF(0x202020u, wallpaper ? 0.f : alpha));
    g.cover(wallpaper, wallpaperArea(), alpha);
    if (desktopSurface) {
        DWM_THUMBNAIL_PROPERTIES props{};
        props.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
        props.fVisible = TRUE;
        props.rcSource = desktopCrop;
        props.rcDestination = {0, 0, LONG(W), LONG(H)};
        props.opacity = BYTE(255 * alpha);
        DwmUpdateThumbnailProperties(desktopSurface->thumb, &props);
    }
    for (auto q : shown) {
        if (!q->thumb)
            continue;
        Box from = q->from;
        float tx = W * .5f + (from.x + from.w * .5f - W * .5f) * .18f;
        Box to{tx - from.w * .045f, H + 12 * k, from.w * .09f, from.h * .09f};
        Box b = mix(from, to, p);
        b.y -= std::sin(p * 3.14159265f) * H * .055f;
        DWM_THUMBNAIL_PROPERTIES props{};
        props.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
        props.rcDestination = b.pixels();
        props.opacity = BYTE(255 * alpha * std::clamp((1 - p) * 2.25f, 0.f, 1.f));
        props.fVisible = props.opacity > 0;
        q->crop(props, {0, 0, LONG(W), LONG(H)});
        DwmUpdateThumbnailProperties(q->thumb, &props);
    }
    g.finish();
    if (!IsWindowVisible(w))
        ShowWindow(w, SW_SHOWNOACTIVATE);
    if (handoff < 0) {
        applyReturn();
        if (returning) {
            queued = false;
            if (!SetTimer(w, 51, 16, nullptr))
                hide();
        }
    }
}
void verticalInput(float delta, float speed, bool end, bool once, VerticalMotion &gate) {
    if (quickActive || switching) {
        if (delta < 0 && !end)
            close(false);
        return;
    }
    if (once) {
        int action = gate.swipe(delta, end);
        if (!action)
            return;
        if (returning && !dragging && handoff == 0) {
            retreat.target = (action > 0) == restoreMode ? 1.f : 0.f;
            retreat.v = 0;
            last = Clock::now();
            queue();
            return;
        }
        if (!visible && startReturn(action > 0)) {
            returnMotion(delta, speed, true, true);
            return;
        }
        if (action > 0)
            open(false);
        else
            close(false);
        return;
    }
    if (!visible && !end)
        startReturn(delta > 0);
    if (returning) {
        // A new contact sequence can arrive while the previous spring settles.
        // Re-grab at the rendered position until native handoff has started.
        if (!end && !dragging && handoff == 0) {
            retreatOrigin = retreat.p;
            retreat.v = 0;
            dragging = true;
        }
        returnMotion(delta, speed, end, false);
        return;
    }
    touch(1, delta, speed, end);
}
