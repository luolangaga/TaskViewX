// Included in Overview. Keep gesture displacement separate from the selected integer index.
// Limit the system backdrop to the switcher panel. Keep the rest of the host transparent.
HWND plate{};
void clearPlate() {
    if (plate)
        DestroyWindow(plate);
    plate = nullptr;
}
bool quickPlate(Box b) {
    if (!plate) {
        plate = CreateWindowEx(
            WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT, L"STATIC",
            L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
        if (!plate)
            return false;
        BOOL dark = !quickLight;
        DwmSetWindowAttribute(plate, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
        int mode = DWMSBT_MAINWINDOW;
        if (FAILED(DwmSetWindowAttribute(plate, DWMWA_SYSTEMBACKDROP_TYPE, &mode, sizeof mode))) {
            clearPlate();
            return false;
        }
        MARGINS margins{-1};
        DwmExtendFrameIntoClientArea(plate, &margins);
        int round = DWMWCP_ROUND;
        DwmSetWindowAttribute(plate, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof round);
        RECT r{};
        GetWindowRect(w, &r);
        SetWindowPos(plate, w, r.left + int(b.x), r.top + int(b.y), int(b.w), int(b.h),
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    return true;
}
bool quickActive = false, quickTitle = true, quickStay = false, quickLight = false, quickDesktop = false;
float quickScroll = 0, quickScale = 1, quickWidth = 284, offset = 0, quickBase = 0;
Spring focusSpring{};
bool quickIcons = true, quickExpand = true;
std::vector<Box> iconSlots;
int iconAt(float x, float y) const {
    for (int i = 0; i < int(iconSlots.size()); ++i)
        if (iconSlots[i].has(x, y))
            return i;
    return -1;
}
float launchTime = 0;
Box launchFrom{}, launchTo{};
bool launching = false;
void renderLaunch(float dt) {
    launchTime += std::min(dt, .04f);
    auto &q = *shown[selected];
    if (launchTime >= .165f || !selectionPresented(q.hwnd, GetForegroundWindow())) {
        hide();
        return;
    }
    float u = launchTime / .165f, t = overviewEase(focus.motion, u, false);
    auto &g = gpu;
    g.ctx->BeginDraw();
    g.ctx->Clear(ColorF(0u, 0.f));
    Box b = mix(launchFrom, launchTo, t);
    b.y -= std::sin(t * 3.14159265f) * 12 * k;
    g.box({b.x - 2 * k, b.y - 2 * k, b.w + 4 * k, b.h + 4 * k}, 9 * k, quickAccent, .6f * (1 - t));
    DWM_THUMBNAIL_PROPERTIES p{};
    p.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_OPACITY | DWM_TNP_RECTSOURCE;
    p.fVisible = TRUE;
    p.rcDestination = b.pixels();
    p.opacity = BYTE(255 * std::min(1.f, (1 - u) * 4));

    q.crop(p, {0, 0, LONG(W), LONG(H)});
    DwmUpdateThumbnailProperties(q.thumb, &p);
    g.finish();
    queue();
}

int quickOrigin = 0;
float lastRaw = 0, travelStart = 0, extremeRaw = 0;
int travelDir = 0;
int holdDir = 0, blockedDir = 0, quickDelay = 420, quickRate = 4;
float peakRaw = 0, stillRaw = 0, rearmRaw = 0;
bool repeating = false;
ULONGLONG nextTick = 0;
int quickSlots() const {
    int cap = std::max(1, int((W * .96f - 20 * k) / (quickWidth + 12 * k)));
    int n = int(shown.size());
    if (n > cap && cap % 2 == 0)
        --cap;
    return std::min(std::max(n, 1), cap);
}
float edgeReach() const { return std::max(1.f, (quickSlots() - 1) * .5f); }
int interval(float raw) const {
    float extra = std::clamp((std::abs(raw - travelStart) - edgeReach() - .42f) / 1.75f, 0.f, 1.f);
    return std::max(65, int(std::round(1000.f / (quickRate * (1 + 1.8f * extra)))));
}
void scheduleRepeat(int ms) {
    nextTick = GetTickCount64() + ms;
    SetTimer(w, 49, ms, nullptr);
}
void stopRepeat() {
    KillTimer(w, 49);
    holdDir = 0;
    repeating = false;
    nextTick = 0;
}
void updateHold(float raw) {
    if (holdDir) {
        if ((peakRaw - raw) * holdDir >= .085f) {
            blockedDir = holdDir;
            rearmRaw = raw;
            if (repeating) {
                selected = std::clamp(int(std::round(offset)), 0, int(shown.size()) - 1);
                focusSpring = {offset, 0, float(selected)};
                snapQuick = true;
                quickBase = selected - peakRaw;
            }
            stopRepeat();
            return;
        }
        if ((raw - peakRaw) * holdDir > 0)
            peakRaw = raw;
        if (!repeating && std::abs(raw - stillRaw) > .045f) {
            stillRaw = raw;
            scheduleRepeat(quickDelay);
        } else if (repeating && nextTick > GetTickCount64() + interval(raw))
            scheduleRepeat(interval(raw));
        return;
    }
    if (blockedDir) {
        if (travelDir != blockedDir || raw * blockedDir < edgeReach() || (raw - rearmRaw) * blockedDir > .23f)
            blockedDir = 0;
        else
            return;
    }
    int dir = travelDir;
    const int slots = quickSlots();
    const int left = int(std::round(quickScroll));
    if (quickSlots() >= int(shown.size()) || !dir || (raw - travelStart) * dir < edgeReach() + .42f ||
        (dir > 0 ? selected < left + slots - 1 : selected > left) || selected + dir < 0 ||
        selected + dir >= int(shown.size()))
        return;
    holdDir = dir;
    stillRaw = peakRaw = raw;
    scheduleRepeat(quickDelay);
}
void repeatTouch() {
    if (!quickActive || !dragging || !holdDir) {
        stopRepeat();
        return;
    }
    auto now = GetTickCount64();
    if (now < nextTick) {
        SetTimer(w, 49, UINT(nextTick - now), nullptr);
        return;
    }
    if (!repeating && snapQuick) {
        scheduleRepeat(16);
        return;
    }
    int target = selected + holdDir;
    if (target < 0 || target >= int(shown.size())) {
        stopRepeat();
        return;
    }
    repeating = true;
    aim(target);
    quickBase = float(target) - lastRaw;
    scheduleRepeat(interval(lastRaw));
}
void cancelHover() { hover = -1; }
void aim(int index) {
    if (shown.empty())
        return;
    index = std::clamp(index, 0, int(shown.size()) - 1);
    if (index == selected)
        return;
    selected = index;
    focusSpring = {offset, 0, float(selected)};
    last = Clock::now();
    snapQuick = true;
    queue();
}
bool snapQuick = false;
int hover = -1, quickDrawn = 0;
POINT lastPointer{};
UINT quickAccent{};
HWND afterDesktop{};
DWORD afterPid{}, afterThread{};
void finishQuick(bool commit) {
    Item *q = commit && !shown.empty() ? shown[selected] : nullptr;
    GUID id = q ? q->desktop : GUID_NULL;
    HWND target = q ? q->hwnd : nullptr;
    if (q) {
        afterPid = q->ownerPid;
        afterThread = q->ownerThread;
    }
    if (q && id == GUID_NULL && quickExpand && q->thumb && q->hit.w > 0 && q->content.w > 0 &&
        IsWindowVisible(w)) {
        DWORD pid{};
        auto tid = GetWindowThreadProcessId(target, &pid);
        if (tid && tid == q->ownerThread && pid == q->ownerPid) {
            RECT r{};
            GetWindowRect(target, &r);
            if (IsIconic(target)) {
                WINDOWPLACEMENT wp{sizeof wp};
                if (GetWindowPlacement(target, &wp)) {
                    r = wp.rcNormalPosition;
                    OffsetRect(&r, monitor.rcWork.left - monitor.rcMonitor.left,
                               monitor.rcWork.top - monitor.rcMonitor.top);
                    if (wp.flags & WPF_RESTORETOMAXIMIZED)
                        r = monitor.rcWork;
                }
            }
            RECT clip{};
            if (IntersectRect(&clip, &r, &monitor.rcWork)) {
                launchFrom = q->content;
                launchTo = {float(r.left - monitor.rcWork.left), float(r.top - monitor.rcWork.top),
                            float(r.right - r.left), float(r.bottom - r.top)};
                for (auto other : shown)
                    if (other != q && other->thumb) {
                        DWM_THUMBNAIL_PROPERTIES p{};
                        p.dwFlags = DWM_TNP_VISIBLE;
                        DwmUpdateThumbnailProperties(other->thumb, &p);
                    }
                stopRepeat();
                cancelHover();
                focus.conceal();
                clearPlate();
                launching = true;
                quickActive = dragging = false;
                gesture = 0;
                launchTime = 0;
                last = Clock::now();
                activate = nullptr;
                focusTarget(target);
                if (!selectionPresented(target, GetForegroundWindow())) {
                    // Let the real restore complete without animating a cached
                    // picture into the old foreground. Never re-dispatch on hide.
                    hide();
                    return;
                }
                queue();
                return;
            }
        }
    }
    activate = id == GUID_NULL ? target : nullptr;
    hide();
    if (id != GUID_NULL && IsWindow(target)) {
        requestDesktop(id);
        afterDesktop = target;
    }
}
void quick(float d, bool end) {
    if (!quickActive) {
        if (end || visible)
            return;
        cancelFocus();
        afterDesktop = nullptr;
        // A second swipe can arrive before the idle refresh. Keep the same
        // DWM registrations for this short handoff, but still verify the desktop.
        if (!prepared && GetTickCount64() >= quickReuseUntil)
            warm();
        if (shell.m) {
            com_ptr<Space> current;
            GUID id{};
            if (shell.current < 0 || FAILED(shell.m->Current(current.put())) || !current ||
                FAILED(current->Id(&id)) || id != shell.ids[shell.current]) {
                if (FAILED(shell.sync()))
                    return;
                enumerate();
            }
        }
        auto fg = GetForegroundWindow();
        auto first = std::find_if(items.begin(), items.end(), [&](auto &item) { return item->hwnd == fg; });
        if (first != items.end())
            std::rotate(items.begin(), first, first + 1);
        std::erase_if(items, [](auto &i) { return !IsWindow(i->hwnd) || !IsWindowVisible(i->hwnd); });
        if (items.empty() && shell.api && shell.current >= 0)
            enumerate(true);
        shown.clear();
        quickDesktop = true;
        for (auto &i : items) {
            if (!IsIconic(i->hwnd) && i->desktop == GUID_NULL)
                quickDesktop = false;
            shown.push_back(i.get());
        }
        quickScale = float(option(L"General", L"Distance", 28, 10, 90)) /
                     option(L"General", L"QuickDistance", 13, 5, 40);
        if (!option(L"General", L"QuickReverse", 0))
            quickScale = -quickScale;
        quickIcons = option(L"General", L"QuickIcons", 1) != 0;
        quickExpand = option(L"General", L"QuickExpand", 1) != 0 && option(L"Alt", L"Speed", 28) > 0;
        iconSlots.clear();
        quickTitle = option(L"General", L"QuickTitle", 1) != 0;
        quickStay = option(L"General", L"QuickStay", 0) != 0;
        quickWidth = option(L"General", L"QuickWidth", 410, 240, 520) * k;
        if (shown.size() >= 3)
            quickWidth = std::min(quickWidth, (W * .96f - 58 * k) / 3.f);
        quickWidth = std::min(quickWidth, H * .78f);
        quickDelay = option(L"General", L"QuickDelay", 420, 120, 1200);
        quickRate = option(L"General", L"QuickRate", 4, 1, 10);
        readFluent();
        GetCursorPos(&lastPointer);
        quickActive = visible = dragging = true;
        snapQuick = false;
        // Keep the foreground window between its most recent neighbours, without wrapping the row.
        quickOrigin = shown.size() > 2 ? int(shown.size() / 2) : 0;
        if (quickOrigin) {
            auto mru = shown;
            for (int j = 0; j < int(mru.size()); j++) {
                int pos = quickOrigin + (j % 2 ? (j + 1) / 2 : -j / 2);
                if (pos >= int(mru.size()))
                    pos = 0;
                shown[pos] = mru[j];
            }
        }
        groups.clear();
        if (!shown.empty() && option(L"General", L"QuickSnapGroups", 1)) {
            auto original = shown[quickOrigin];
            collectGroups();
            quickOrigin = int(std::find(shown.begin(), shown.end(), original) - shown.begin());
        }
        selected = quickOrigin;
        quickScroll = float(std::max(0, selected - quickSlots() / 2));
        quickBase = offset = float(selected);
        travelDir = 0;
        travelStart = extremeRaw = lastRaw = 0;
        blockedDir = 0;

        stopRepeat();
        hover = -1;
        prepared = false;
        gesture = 3;
        desktopGoal = -1;
        activate = nullptr;
        backdrop(w, 0);
        previousMaterial = 0;
        tabs.clear();
    } else if (!dragging) {
        if (end)
            return;
        quickBase = float(selected);
        travelDir = 0;
        travelStart = extremeRaw = lastRaw = 0;
        blockedDir = 0;

        dragging = true;
    }
    float raw = d * quickScale;
    if (!end && !shown.empty() && raw != lastRaw) {
        cancelHover();
        float delta = raw - lastRaw;
        lastRaw = raw;
        if (!travelDir || (raw - extremeRaw) * travelDir <= -.085f) {
            travelStart = extremeRaw;
            travelDir = delta > 0 ? 1 : -1;
            extremeRaw = raw;
        } else if ((raw - extremeRaw) * travelDir > 0)
            extremeRaw = raw;
        if ((selected == quickOrigin || selected == quickOrigin + travelDir) && !repeating &&
            travelStart * travelDir > 0 && std::abs(travelStart) < .6f)
            travelStart = 0;
        if (holdDir)
            updateHold(raw);
        if (!repeating) {
            // Discard displacement beyond either end, so a reversal moves immediately.
            float pos = std::clamp(quickBase + raw, 0.f, float(shown.size() - 1));
            quickBase = pos - raw;
            aim(detent(pos, selected, int(shown.size())));
        }
        if (!holdDir)
            updateHold(raw);
    }
    if (end) {
        if (repeating && !shown.empty())
            selected = std::clamp(int(std::round(offset)), 0, int(shown.size()) - 1);
        stopRepeat();
        dragging = false;
        bool commit = !shown.empty() && (selected != quickOrigin || (quickDesktop && std::abs(raw) > .30f));
        if (quickStay && !shown.empty()) {
            queue();
            return;
        }
        cancelHover();
        finishQuick(commit);
        return;
    }
    queue();
}
void quickMove(int direction) {

    cancelHover();
    aim(selected + direction);
}
void quickPointer(UINT msg, int index) {

    if (msg == WM_MOUSEMOVE) {
        POINT pt;
        GetCursorPos(&pt);
        if (pt.x == lastPointer.x && pt.y == lastPointer.y)
            return;
        lastPointer = pt;
        if (dragging)
            return;
        if (hover != index) {
            hover = index;
            queue();
        }
    } else if (msg == WM_LBUTTONUP || msg == WM_RBUTTONUP) {
        if (index >= 0)
            selected = index;
        finishQuick(index >= 0 && msg == WM_LBUTTONUP);
    }
}
void renderQuick(float dt) {
    if (snapQuick) {
        focusSpring.step(dt, repeating ? std::max(65.f, 7500.f / interval(lastRaw)) : 65.f, 1);
        offset = focusSpring.p;
        if (std::abs(offset - focusSpring.target) < .018f) {
            offset = focusSpring.target;
            snapQuick = false;

        } else
            queue();
    }
    auto &g = gpu;
    g.ctx->BeginDraw();
    g.ctx->Clear(ColorF(0u, 0.f));
    const int n = int(shown.size());
    float gap = 12 * k, pad = 16 * k, cw = std::min(quickWidth, W * .84f), stride = cw + gap;
    int count = quickSlots();
    float width = stride * count - gap + 2 * pad, head = quickTitle ? 40 * k : 12 * k, ph = cw * .64f;
    float ch = ph + head + 10 * k, height = ch + 2 * pad +
                                            (quickIcons && n ? 48 * k
                                             : n > count     ? 16 * k
                                                             : 0.f);
    Box panel{(W - width) * .5f, (H - height) * .5f, width, height};

    UINT ink = quickLight ? 0x181818 : 0xffffff;
    for (int i = 12; i > 0; i--) {
        float t = i * k;
        g.box({panel.x - t, panel.y - t + 5 * k, width + 2 * t, height + 2 * t}, 12 * k + t, 0, .022f);
    }
    g.box(panel, 12 * k, surface(), quickPlate(panel) ? .38f : .96f);
    g.box(panel, 12 * k, ink, .14f, k);
    Box area{panel.x + pad - 3 * k, panel.y + pad - 3 * k, width - 2 * pad + 6 * k, ch + 6 * k};
    g.ctx->PushAxisAlignedClip(area.rect(), D2D1_ANTIALIAS_MODE_ALIASED);
    if (!n)
        g.label(option(L"General", L"English", 0) ? L"No open windows" : L"没有可切换的窗口", area, 1, true,
                ink);
    quickDrawn = 0;
    float cursor = std::clamp(offset, 0.f, float(std::max(0, n - 1)));
    // Move the outline first. Scroll the previews once the outline reaches the edge.

    // Keep the viewport in place on reversal until the opposite edge is reached.
    quickScroll =
        std::clamp(std::clamp(quickScroll, cursor - count + 1.f, cursor), 0.f, float(std::max(0, n - count)));
    float firstCenter = W * .5f - (count - 1) * .5f * stride;
    for (int i = 0; i < n; i++) {
        auto &q = *shown[i];
        float center = firstCenter + (i - quickScroll) * stride;
        float emphasis = std::max(0.f, 1.f - std::abs(i - cursor));
        bool hot = hover == i;
        float lift = (hot ? 3.f : 2.f * emphasis) * k;
        Box card{center - cw / 2, panel.y + pad - lift, cw, ch};
        RECT clip{}, bounds = area.pixels(), r = card.pixels();
        bool in = IntersectRect(&clip, &bounds, &r) != FALSE;
        q.hit = {};
        DWM_THUMBNAIL_PROPERTIES prop{};
        prop.dwFlags = DWM_TNP_VISIBLE;
        if (in) {
            q.hit = {float(clip.left), float(clip.top), float(clip.right - clip.left),
                     float(clip.bottom - clip.top)};
            g.box(card, 8 * k, 0xffffff, quickLight ? (hot ? .99f : .74f) : (hot ? .115f : .055f));
            g.box(card, 8 * k, ink, .09f, k);

            if (i == selected)
                g.box({card.x + 4 * k, card.y + 10 * k, 3 * k, 20 * k}, 1.5f * k, quickAccent, 1);
            if (quickTitle) {
                g.cover(q.icon.get(), {card.x + 11 * k, card.y + 10 * k, 20 * k, 20 * k}, 1);
                if (card.x < area.x || card.x + cw > area.x + area.w ||
                    !xamlCaption(focus.motion, q.name.c_str(), card.x / k + 39, card.y / k + 10, cw / k - 49,
                                 ink, 1))
                    g.label(q.name, {card.x + 39 * k, card.y, cw - 49 * k, head}, 1, false, ink);
            }
            Box well{card.x + 10 * k, card.y + head, cw - 20 * k, ph};
            g.box(well, 5 * k, 0, quickLight ? .046f : .20f);
            float pw = std::min(well.w, ph * q.ratio), hh = pw / q.ratio;
            Box b{center - pw / 2, well.y + (ph - hh) / 2, pw, hh};
            q.content = b;
            RECT dst = b.pixels();
            if (q.thumb && IntersectRect(&prop.rcDestination, &bounds, &dst)) {
                SIZE native{};
                if (SUCCEEDED(DwmQueryThumbnailSourceSize(q.thumb, &native)) && native.cx > 0 &&
                    native.cy > 0) {
                    auto srcX = [&](LONG x) { return MulDiv(x - dst.left, native.cx, dst.right - dst.left); };
                    prop.rcSource = {srcX(prop.rcDestination.left), 0, srcX(prop.rcDestination.right),
                                     native.cy};
                    prop.fVisible = TRUE;
                    prop.opacity = 255;
                    prop.dwFlags |= DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_OPACITY;
                }
            }
            if (!prop.fVisible)
                g.cover(q.icon.get(), {center - 22 * k, well.y + ph / 2 - 22 * k, 44 * k, 44 * k}, 1);
        }
        if (q.thumb && SUCCEEDED(DwmUpdateThumbnailProperties(q.thumb, &prop)) && prop.fVisible)
            quickDrawn++;
    }
    if (n) {
        float x = firstCenter + (cursor - quickScroll) * stride;
        Box rect{x - cw / 2, panel.y + pad - 2 * k, cw, ch};
        Box goal = rect;
        goal.x = firstCenter + std::clamp(selected - quickScroll, 0.f, float(count - 1)) * stride - cw / 2;
        focusFrame(rect, 1, goal, repeating ? std::min(165, interval(lastRaw)) : 210);
    }
    g.ctx->PopAxisAlignedClip();
    iconSlots.clear();
    if (quickIcons && n) {
        float step = std::min(36 * k, (width - 2 * pad) / n), left = (W - n * step) * .5f,
              y = panel.y + height - 32 * k;
        g.box({left + quickScroll * step, y - 17 * k, step * count, 34 * k}, 9 * k, ink, .072f);
        g.box({left + cursor * step, y - 17 * k, step, 34 * k}, 8 * k, quickAccent, .22f);
        for (int i = 0; i < n; ++i) {
            float weight = std::max(0.f, 1 - std::abs(i - cursor));
            float s = std::min(step * .82f, (20 + 4 * weight) * k), x = left + (i + .5f) * step;
            iconSlots.push_back({x - step * .5f, y - 18 * k, step, 38 * k});
            Box img{x - s / 2, y - s / 2 - weight * 2 * k, s, s};
            if (shown[i]->icon)
                g.cover(shown[i]->icon.get(), img, .84f + .16f * weight);
            else
                g.box(img, s * .2f, ink, .45f);
        }
        for (auto &group : groups)
            if (group.count > 1) {
                float x = left + group.first * step;
                g.box({x + 2 * k, y + 21 * k, group.count * step - 4 * k, 2 * k}, k, ink, .30f);
            }
        float mark = std::min(14 * k, step * .82f);
        g.box({left + (selected + .5f) * step - mark / 2, y + 14 * k, mark, 3 * k}, 1.5f * k, quickAccent, 1);
    } else if (n > count) {
        float track = std::min(170 * k, width * .54f), y = panel.y + height - 15 * k;
        g.box({(W - track) / 2, y, track, 3 * k}, 1.5f * k, ink, .105f);
        float thumb = track * std::min(1.f, std::max(.12f, float(count) / n));
        float f = n > 1 ? quickScroll / (n - count) : 0;
        g.box({(W - track) / 2 + f * (track - thumb), y, thumb, 3 * k}, 1.5f * k, quickAccent, .96f);
    }
    g.finish();
    if (!IsWindowVisible(w))
        ShowWindow(w, SW_SHOWNOACTIVATE);
    if (n)
        focus.reveal();
}

void readFluent() {
    DWORD light = 1, z = sizeof light;
    RegGetValue(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &z);
    int theme = option(L"General", L"Theme", 0, 0, 2);
    quickLight = theme ? theme == 1 : light != 0;
    quickAccent = quickLight ? 0x0067c0 : 0x60cdff;
    try {
        using namespace winrt::Windows::UI::ViewManagement;
        auto c =
            UISettings().GetColorValue(quickLight ? UIColorType::AccentDark1 : UIColorType::AccentLight2);
        quickAccent = (UINT(c.R) << 16) | (UINT(c.G) << 8) | c.B;
    } catch (winrt::hresult_error const &) {
    }
}
Box ring{};
void focusFrame(Box b, float alpha, Box goal = {}, int ms = 0) {
    ring = b;
    gpu.box(b, 8 * k, quickAccent, alpha * .10f);
    if (!layerFailed) {
        try {
            focus.place(w, gpu, focus.motion && ms ? goal : b, k, quickAccent, alpha, ms);
        } catch (winrt::hresult_error const &) {
            focus.reset();
            layerFailed = true;
        }
    }
    if (layerFailed)
        gpu.box(b, 8 * k, quickAccent, alpha, 2.4f * k);
}
float glide(float x) {
    float t = x - std::floor(x);
    return std::floor(x) + t * t * (3 - 2 * t);
}
