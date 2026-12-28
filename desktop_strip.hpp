// Included in Overview. Positions are in physical pixels, scroll in desktop slots.
struct Strip {
    Spring scroll{};
    Box bounds{}, previous{}, next{};
    int capacity = 1, hot = -1, closeHot = -1;
    float pitch = 0, selectedX = 0, panelWidth = 0;
    bool ready = false;
    struct Slot {
        GUID id;
        float x, hover, close;
    };
    std::vector<Slot> slots;
    GUID down{}, deleting{};
    float removal = 0;
    bool downClose = false;
    void move(float delta, int count) {
        if (delta != 0)
            hot = closeHot = -1;
        scroll.target = std::clamp(scroll.target + delta, 0.f, float(std::max(0, count - capacity)));
    }
    void reveal(int index, int count) {
        scroll.target = std::clamp(scroll.target, float(index - capacity + 1), float(index));
        move(0, count);
    }
} strip;
void startRemoval(GUID id) {
    if (!visible || closing || strip.deleting != GUID_NULL || id == GUID_NULL)
        return;
    strip.deleting = id;
    strip.removal = 0;
    last = Clock::now();
    queue();
}
HRESULT finishRemoval() {
    GUID id = strip.deleting;
    strip.deleting = {};
    strip.removal = 0;
    if (id == GUID_NULL || FAILED(shell.sync()) || shell.ids.size() < 2)
        return S_FALSE;
    auto it = std::find(shell.ids.begin(), shell.ids.end(), id);
    if (it == shell.ids.end())
        return S_FALSE;
    int index = int(it - shell.ids.begin());
    auto fallback = index == shell.current ? (index ? index - 1 : 1) : shell.current;
    auto hr = shell.m->Remove(shell.spaces[index].get(), shell.spaces[fallback].get());
    shell.sync();
    if (SUCCEEDED(hr))
        std::erase_if(histories, [&](auto &h) { return h.id == id; });
    return hr;
}
void drawStrip(float dt, float alpha, UINT color) {
    auto &g = gpu;
    auto &s = strip;
    int n = int(shell.ids.size());
    if (!n)
        return;
    bool preview = style.previews();
    float tw = (preview ? 180.f : 148.f) * k, th = (preview ? 132.f : 39.f) * k;
    float sy = style.bar ? H - th - 15 * k : 18 * k;
    sy += (style.bar ? 1 : -1) * (th + 24 * k) * (1 - alpha);
    float add = 64 * k, arrow = 30 * k;
    bool overflow = n * tw + add > W * .94f;
    int capacity = overflow ? std::max(1, int((W * .94f - add - 2 * arrow) / tw)) : n;
    bool init = !s.ready || s.pitch != tw || s.capacity != capacity;
    s.pitch = tw;
    s.capacity = capacity;
    bool changed = tabIds != shell.ids;
    if (!s.ready || changed || init) {
        if (!s.ready || init)
            s.reveal(shell.current, n);
        if (insertion == 0)
            s.reveal(n - 1, n);
        s.move(0, n);
        if (!s.ready)
            s.scroll.p = s.scroll.target;
        std::vector<Strip::Slot> slots;
        slots.reserve(n);
        for (int i = 0; i < n; ++i) {
            auto id = shell.ids[i];
            auto old = std::find_if(s.slots.begin(), s.slots.end(), [&](auto &a) { return a.id == id; });
            slots.push_back(old == s.slots.end() ? Strip::Slot{id, float(i), 0, 0} : *old);
        }
        s.slots = std::move(slots);
        s.hot = s.closeHot = -1;
    }
    tabIds = shell.ids;
    auto advance = [&](float &value, float target) {
        if (style.speed <= 0 || std::abs(value - target) < .001f) {
            value = target;
            return;
        }
        value = std::lerp(value, target, 1.f - std::exp(-std::min(.05f, dt) * style.speed * .95f));
        queue();
    };
    if (style.speed <= 0)
        s.scroll = {s.scroll.target, 0, s.scroll.target};
    else if (s.scroll.step(dt, style.speed * 1.5f, 1))
        queue();
    if (insertion < 1) {
        insertion = style.speed <= 0 ? 1 : std::min(1.f, insertion + std::min(dt, .05f) * style.speed / 6.f);
        queue();
    }
    float grow = overviewEase(focus.motion, insertion, false);
    if (s.deleting != GUID_NULL) {
        s.removal = style.speed <= 0 ? 1 : std::min(1.f, s.removal + std::min(dt, .05f) * style.speed / 4.8f);
        queue();
    }
    if (!s.ready)
        s.panelWidth = capacity * tw;
    advance(s.panelWidth, capacity * tw);
    float width = s.panelWidth, left = (W - width - add) * .5f;
    float pad = overflow ? arrow : 0;
    s.bounds = {left - pad - 6 * k, sy - 5 * k, width + add + 2 * pad + 12 * k, th + 10 * k};
    g.box(s.bounds, 16 * k, surface(), (style.material == 4 ? .52f : .77f) * alpha);
    s.previous = s.next = {};
    if (overflow) {
        s.previous = {left - arrow, sy, arrow, th};
        s.next = {left + width, sy, arrow, th};
        g.label(L"❮", s.previous, alpha * (s.scroll.target > 0 ? .93f : .25f), true, inkColor());
        g.label(L"❯", s.next, alpha * (s.scroll.target < n - capacity ? .93f : .25f), true, inkColor());
    }
    RECT viewport = Box{left, sy - 4 * k, width, th + 8 * k}.pixels();
    g.ctx->PushAxisAlignedClip(RectF(left, sy - 4 * k, left + width, sy + th + 4 * k),
                               D2D1_ANTIALIAS_MODE_ALIASED);
    auto clip = [&](Box box) {
        float end = std::min(left + width, box.x + box.w);
        box.x = std::max(left, box.x);
        box.w = std::max(0.f, end - box.x);
        return box;
    };
    tabs.assign(n + 1, {});
    tabClose.assign(n + 1, {});
    for (int i = 0; i < n; i++)
        advance(s.slots[i].x, float(i));
    int choice = shell.current;
    if (exitDesktop != GUID_NULL) {
        auto it = std::find(tabIds.begin(), tabIds.end(), exitDesktop);
        if (it != tabIds.end())
            choice = int(it - tabIds.begin());
    }
    if (!s.ready)
        s.selectedX = s.slots[choice].x;
    s.ready = true;
    advance(s.selectedX, s.slots[choice].x);
    float origin = left - s.scroll.p * tw;
    Box highlight{origin + s.selectedX * tw + 2 * k, sy, tw - 4 * k, th};
    if (style.desktop != 2)
        g.box(highlight, 10 * k, color, .19f * alpha);
    g.box(highlight, 10 * k, color, .94f * alpha, 1.7f * k);
    for (int i = 0; i < n; ++i) {
        auto &slot = s.slots[i];
        advance(slot.hover, i == s.hot ? 1.f : 0.f);
        advance(slot.close, i == s.closeHot ? 1.f : 0.f);
        float fade = slot.id == s.deleting ? 1 - overviewEase(focus.motion, s.removal, true)
                     : slot.id == newDesk  ? grow
                                           : 1;
        float a = alpha * fade;
        Box t{origin + slot.x * tw, sy, tw, th};
        tabs[i] = clip(t);
        bool show = tabs[i].w > 0 && a > .01f;
        if (!show) {
            for (auto &m : mini)
                if (m.id == slot.id && m.onScreen) {
                    DWM_THUMBNAIL_PROPERTIES hide{DWM_TNP_VISIBLE};
                    DwmUpdateThumbnailProperties(m.q->thumb, &hide);
                    m.onScreen = false;
                }
            continue;
        }
        t.y += (style.bar ? 1 : -1) * 14 * k * (1 - fade);
        g.box({t.x + 3 * k, t.y, tw - 6 * k, th}, 10 * k, inkColor(), slot.hover * .08f * a);
        if (i == dropDesk)
            g.box(t, 10 * k, color, .96f, 2 * k);
        if (preview) {
            float inset = 8 * k + (1 - fade) * tw * .08f;
            Box b{t.x + inset, t.y + 33 * k, tw - 2 * inset, (th - 42 * k) * (.85f + .15f * fade)};
            g.box(b, 6 * k, 0x30333c, a);
            g.cover(g.picture(shell.walls[i], 440), b, a);
            if (moving < 0)
                for (auto &m : mini)
                    if (m.id == slot.id) {
                        auto r = m.q->from;
                        Box z{b.x + b.w * r.x, b.y + b.h * r.y, b.w * r.w, b.h * r.h};
                        DWM_THUMBNAIL_PROPERTIES props{};
                        props.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_OPACITY | DWM_TNP_RECTDESTINATION;
                        props.rcDestination = z.pixels();
                        props.opacity = BYTE(255 * a);
                        props.fVisible = a > .04f;
                        m.q->crop(props, viewport);
                        DwmUpdateThumbnailProperties(m.q->thumb, &props);
                        m.onScreen = !!props.fVisible;
                    }
            t.h = 32 * k;
        }
        if (n > 1) {
            Box close{t.x + tw - 34 * k, t.y + (t.h - 26 * k) / 2, 26 * k, 26 * k};
            tabClose[i] = clip(close);
            g.box(close, 5 * k, 0xc42b1c, slot.close * .94f * a);
            g.label(L"×", close, a, true, slot.close > .4f ? 0xffffff : inkColor());
            t.w -= 32 * k;
        }
        t.x += 8 * k;
        t.w -= 12 * k;
        g.label(shell.names[i], t, a, !preview, inkColor());
    }
    g.box({highlight.x + highlight.w * .37f, sy + th - 5 * k, highlight.w * .26f, 3 * k}, 1.5f * k, color,
          alpha);
    g.ctx->PopAxisAlignedClip();
    tabs.back() = {left + width + pad, sy, add, th};
    advance(addHover, s.hot == n ? 1.f : 0.f);
    g.box(tabs.back(), 9 * k, inkColor(), (.035f + addHover * .09f) * alpha);
    g.label(L"＋", tabs.back(), alpha, true, inkColor());
}
float addHover = 0;
