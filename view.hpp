#pragma once
#include "gpu.hpp"
#include <dxgi1_3.h>
#include "focus.hpp"
#include "touch.hpp"
#include <chrono>
#include <memory>
#include <cwctype>
#include <winrt/Windows.UI.ViewManagement.h>
using Clock = std::chrono::steady_clock;
struct Item {
    DWORD ownerPid{}, ownerThread{};
    Box exitAnchor{};
    com_ptr<ID2D1Bitmap> icon;
    HWND hwnd{};
    GUID desktop{};
    HTHUMBNAIL thumb{};
    SIZE nativeSize{};
    void crop(DWM_THUMBNAIL_PROPERTIES &p, RECT bounds) {
        RECT dst = p.rcDestination, clip{};
        if (!p.fVisible || !IntersectRect(&clip, &bounds, &dst)) {
            p.dwFlags = DWM_TNP_VISIBLE;
            p.fVisible = FALSE;
            return;
        }
        if (!nativeSize.cx || !nativeSize.cy)
            DwmQueryThumbnailSourceSize(thumb, &nativeSize);
        if (nativeSize.cx <= 0 || nativeSize.cy <= 0)
            return;
        auto x = [&](LONG a) { return MulDiv(a - dst.left, nativeSize.cx, dst.right - dst.left); };
        auto y = [&](LONG a) { return MulDiv(a - dst.top, nativeSize.cy, dst.bottom - dst.top); };
        p.dwFlags |= DWM_TNP_RECTSOURCE;
        p.rcDestination = clip;
        p.rcSource = {x(clip.left), y(clip.top), x(clip.right), y(clip.bottom)};
    }
    wstring name, app;
    Box from, to, hit, prior, content, closeHit, labelBox;
    bool concealed = false;
    void raise(HWND dest) {
        HTHUMBNAIL fresh{};
        if (SUCCEEDED(DwmRegisterThumbnail(dest, hwnd, &fresh))) {
            if (thumb)
                DwmUnregisterThumbnail(thumb);
            thumb = fresh;
            nativeSize = {};
        }
    }
    float ratio = 1;
    ~Item() {
        if (thumb)
            DwmUnregisterThumbnail(thumb);
    }
};
inline wstring lower(wstring s) {
    for (auto &c : s)
        c = wchar_t(towlower(c));
    return s;
}
struct Overview {
    HWND w{};
    DesktopShell shell;
    Style style;
    GPU gpu;
    FocusLayer focus;
    bool layerFailed = false;
    std::vector<std::unique_ptr<Item>> items;
    std::vector<Item *> shown;
    std::vector<Box> tabs;
    std::vector<GUID> tabIds;
    wstring imagePath;
    struct Mini {
        std::unique_ptr<Item> q;
        GUID id;
        RECT crop;
        bool onScreen = false;
    };
    std::vector<Mini> mini;
    void miniatures() {
        mini.clear();
        if (!shell.api || shell.current < 0)
            return;
        EnumWindows(
            [](HWND h, LPARAM l) -> BOOL {
                auto &v = *(Overview *)l;
                DWORD pid;
                GetWindowThreadProcessId(h, &pid);
                if (pid == GetCurrentProcessId() || !IsWindowVisible(h) || IsIconic(h) ||
                    GetWindow(h, GW_OWNER) || !GetWindowTextLength(h) ||
                    (GetWindowLong(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
                    return TRUE;
                GUID id{};
                RECT r{}, clip{};
                auto m = v.monitor.rcWork;
                if (!GetWindowRect(h, &r) || !IntersectRect(&clip, &m, &r) ||
                    FAILED(v.shell.api->GetWindowDesktopId(h, &id)))
                    return TRUE;
                auto a = std::make_unique<Item>();
                a->hwnd = h;
                if (FAILED(DwmRegisterThumbnail(v.w, h, &a->thumb)))
                    return TRUE;
                a->from = {float(clip.left - m.left) / v.W, float(clip.top - m.top) / v.H,
                           float(clip.right - clip.left) / v.W, float(clip.bottom - clip.top) / v.H};
                SIZE native{r.right - r.left, r.bottom - r.top};
                DwmQueryThumbnailSourceSize(a->thumb, &native);
                auto relX = [&](LONG x) { return MulDiv(x - r.left, native.cx, r.right - r.left); };
                auto relY = [&](LONG y) { return MulDiv(y - r.top, native.cy, r.bottom - r.top); };
                RECT crop{relX(clip.left), relY(clip.top), relX(clip.right), relY(clip.bottom)};
                v.mini.push_back({std::move(a), id, crop});
                return TRUE;
            },
            (LPARAM)this);
        // EnumWindows returns the top window first. DWM puts the last registration on top.
        for (auto it = mini.rbegin(); it != mini.rend(); ++it)
            it->q->raise(w);
        for (auto &path : shell.walls) {
            gpu.picture(path, 440);
        }
    }
    wstring filter;
    int selected = 0, gesture = 0, startIndex = 0, desktopGoal = -1;
    float W = 0, H = 0, k = 1, startProgress = 0;
    Spring progress, slide, reflow;
    int previousMaterial = -1;
    bool prepared = false;
    ULONGLONG quickReuseUntil = 0;
    bool visible = false, alt = false, dragging = false, queued = false;
    HWND activate{};
    Clock::time_point last;
    MONITORINFO monitor{sizeof monitor};
    Box wallpaperArea() const {
        auto r = monitor.rcMonitor, m = monitor.rcWork;
        return {float(r.left - m.left), float(r.top - m.top), float(r.right - r.left),
                float(r.bottom - r.top)};
    }
    void queue() { queued = true; }
    // Re-read geometry at the start of each transition. The warm cache can predate a move or resize.
    void refreshSources() {
        auto m = monitor.rcWork;
        HRGN freeArea = CreateRectRgn(m.left, m.top, m.right, m.bottom);
        std::vector<Item *> stack;
        for (auto &item : items)
            item->concealed = true;
        for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT)) {
            auto it = std::find_if(items.begin(), items.end(), [&](auto &q) { return q->hwnd == h; });
            if (it == items.end())
                continue;
            auto &a = **it;
            RECT r{};
            a.concealed = IsIconic(h) || !GetWindowRect(h, &r) || !RectInRegion(freeArea, &r);
            if (a.concealed)
                continue;
            SIZE size{r.right - r.left, r.bottom - r.top};
            if (a.thumb)
                DwmQueryThumbnailSourceSize(a.thumb, &size);
            if (size.cx > 0 && size.cy > 0)
                a.ratio = float(size.cx) / size.cy;
            a.from = {float(r.left - m.left), float(r.top - m.top), float(r.right - r.left),
                      float(r.bottom - r.top)};
            stack.push_back(&a);
            if (!(GetWindowLong(h, GWL_EXSTYLE) & WS_EX_LAYERED)) {
                HRGN covered = CreateRectRgnIndirect(&r);
                CombineRgn(freeArea, freeArea, covered, RGN_DIFF);
                DeleteObject(covered);
            }
        }
        DeleteObject(freeArea);
        // DWM draws later thumbnail registrations above earlier ones.
        for (auto i = stack.rbegin(); i != stack.rend(); ++i)
            (*i)->raise(w);
    }
    int moving = -1, dropDesk = -1;
    float downX = 0, downY = 0, dragX = 0, dragY = 0;
    Box grip{};
    void drag(int index, float x, float y, int desk) {
        if (index < 0 || index >= int(shown.size()))
            return;
        if (moving < 0) {
            if (std::hypot(x - downX, y - downY) < 5 * k)
                return;
            moving = index;
            selected = index;
            grip = shown[index]->content;
            shown[index]->raise(w);
        }
        dragX = x - downX;
        dragY = y - downY;
        dropDesk = desk;
        queue();
    }
    void finishDrag(int target) {
        int index = moving;
        moving = dropDesk = -1;
        if (index < 0 || index >= int(shown.size()))
            return;
        auto source = shown[index];
        if (target >= 0 && target < int(shown.size()) && target != index) {
            auto a = std::find_if(items.begin(), items.end(), [&](auto &q) { return q.get() == source; });
            auto b =
                std::find_if(items.begin(), items.end(), [&](auto &q) { return q.get() == shown[target]; });
            if (a < b)
                std::rotate(a, a + 1, b + 1);
            else
                std::rotate(b, a, a + 1);
        }
        layout(true);
        auto it = std::find(shown.begin(), shown.end(), source);
        if (it != shown.end())
            selected = int(it - shown.begin());
        queue();
    }
    bool remoteOnly = false;
    void enumerate(bool remote = false) {
        remoteOnly = remote;
        auto previous = std::move(items);
        items.clear();
        shown.clear();
        EnumWindows(
            [](HWND h, LPARAM l) -> BOOL {
                auto &v = *(Overview *)l;
                DWORD pid = 0;
                DWORD thread = GetWindowThreadProcessId(h, &pid);
                if (pid == GetCurrentProcessId() || !IsWindowVisible(h) || h == GetShellWindow() ||
                    !GetWindowTextLength(h))
                    return TRUE;
                LONG ex = GetWindowLong(h, GWL_EXSTYLE);
                if (!(ex & WS_EX_APPWINDOW) &&
                    ((ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) || GetWindow(h, GW_OWNER)))
                    return TRUE;
                DWORD cloak = 0;
                DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof cloak);
                GUID desktop{};
                if (v.remoteOnly) {
                    if (!(cloak & DWM_CLOAKED_SHELL) || (cloak & DWM_CLOAKED_APP) ||
                        FAILED(v.shell.api->GetWindowDesktopId(h, &desktop)) || desktop == GUID_NULL ||
                        desktop == v.shell.ids[v.shell.current] ||
                        std::find(v.shell.ids.begin(), v.shell.ids.end(), desktop) == v.shell.ids.end())
                        return TRUE;
                } else if (cloak)
                    return TRUE;
                // Cloaking excludes other desktops while retaining pinned windows.
                RECT r{};
                if (!GetWindowRect(h, &r))
                    return TRUE;
                auto q = std::make_unique<Item>();
                q->hwnd = h;
                q->ownerPid = pid;
                q->ownerThread = thread;
                wchar_t buf[1024]{};
                GetWindowText(h, buf, 1024);
                q->name = buf;
                q->desktop = desktop;
                if (desktop != GUID_NULL)
                    q->name = v.shell.names[std::find(v.shell.ids.begin(), v.shell.ids.end(), desktop) -
                                            v.shell.ids.begin()] +
                              L"  ·  " + q->name;
                HANDLE ph = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                if (ph) {
                    DWORD z = 1024;
                    if (QueryFullProcessImageName(ph, 0, buf, &z)) {
                        q->app = buf;
                    }
                    CloseHandle(ph);
                }

                SIZE sz{r.right - r.left, r.bottom - r.top};
                if (SUCCEEDED(DwmRegisterThumbnail(v.w, h, &q->thumb)))
                    DwmQueryThumbnailSourceSize(q->thumb, &sz);
                q->ratio = std::clamp(float(sz.cx) / std::max(1L, sz.cy), .1f, 10.f);
                auto m = v.monitor.rcWork;
                q->from = {float(r.left - m.left), float(r.top - m.top), float(sz.cx), float(sz.cy)};
                if (IsIconic(h) || !IntersectRect(&r, &m, &r))
                    q->from = {v.W * .5f, v.H, 2 * q->ratio, 2};
                v.items.push_back(std::move(q));
                return TRUE;
            },
            (LPARAM)this);
        for (auto &q : items) {
            auto old = std::find_if(previous.begin(), previous.end(), [&](auto &p) {
                return p->hwnd == q->hwnd && p->ownerPid == q->ownerPid && p->ownerThread == q->ownerThread;
            });
            if (old != previous.end())
                q->icon = std::move((*old)->icon);
            if (!q->icon)
                q->icon = gpu.appIcon(q->hwnd, q->app.c_str());
            q->app.erase(0, q->app.rfind(L'\\') + 1);
        }
        if (style.sort)
            std::stable_sort(items.begin(), items.end(), [&](auto &a, auto &b) {
                return style.sort == 1 ? a->app < b->app : a->name < b->name;
            });
    }
    POINT selectionPointer{};
    bool keySelection = false;
    void keyboardOwnsSelection() {
        GetCursorPos(&selectionPointer);
        keySelection = true;
    }
    bool pointerMoved(POINT point) {
        if (!keySelection)
            return true;
        if (std::hypot(double(point.x - selectionPointer.x), double(point.y - selectionPointer.y)) < 4 * k)
            return false;
        keySelection = false;
        return true;
    }
    HWND chosen() const {
        return selected >= 0 && selected < int(shown.size()) ? shown[selected]->hwnd : nullptr;
    }
    void restoreSelection(HWND keep, int fallback) {
        selected = std::clamp(fallback, 0, std::max(0, int(shown.size()) - 1));
        if (keep)
            for (int i = 0; i < int(shown.size()); ++i)
                if (shown[i]->hwnd == keep) {
                    selected = i;
                    break;
                }
    }
#include "groups.hpp"
    Spring scroll{};
    float scrollMax = 0, wheelCarry = 0, barCarry = 0;
    bool horizontal = false;
    int firstTab = 0, tabCapacity = 1;
    std::vector<Box> tabClose;
    void revealSelected() {
        if (scrollMax <= 0 || !chosen())
            return;
        auto b = shown[selected]->to;
        float start = horizontal ? b.x : b.y;
        float end = start + (horizontal ? b.w : b.h);
        float edge = (style.previews() ? 166.f : 86.f) * k;
        float low = horizontal ? 0.f : (style.showBar() && !style.bar ? edge : 0) + 40 * k;
        float high = horizontal ? W : H - (style.showBar() && style.bar ? edge : 0) - 40 * k;
        if (start < scroll.target + low)
            scroll.target = start - low;
        else if (end > scroll.target + high)
            scroll.target = end - high;
        scroll.target = std::clamp(scroll.target, 0.f, scrollMax);
    }
    void wheel(float delta, float x, float y) {
        if (!visible || switching || launching || returning || closing || dragging || moving >= 0)
            return;
        bool overBar =
            !quickActive && std::any_of(tabs.begin(), tabs.end(), [&](Box b) { return b.has(x, y); });
        if (!overBar && !quickActive && scrollMax > 0) {
            scroll.target = std::clamp(scroll.target + delta * 132 * k, 0.f, scrollMax);
            keyboardOwnsSelection();
            queue();
            return;
        }
        float &carry = overBar ? barCarry : wheelCarry;
        carry += delta;
        int steps = int(carry);
        carry -= steps;
        if (!steps)
            return;
        if (overBar)
            firstTab = std::clamp(firstTab + steps, 0, std::max(0, int(shell.ids.size()) - tabCapacity));
        else if (quickActive)
            quickMove(steps);
        else if (!shown.empty()) {
            selected = std::clamp(selected + steps, 0, int(shown.size()) - 1);
            keyboardOwnsSelection();
        }
        queue();
    }
    void layout(bool animate) {
        scrollMax = 0;
        horizontal = style.layout == 1;
        groups.clear();
        auto keep = chosen();
        shown.clear();
        selected = 0;
        auto search = lower(filter);
        for (auto &q : items) {
            if (lower(q->name + L" " + q->app).find(search) != wstring::npos)
                shown.push_back(q.get());
            else if (q->thumb) {
                DWM_THUMBNAIL_PROPERTIES props{DWM_TNP_VISIBLE};
                DwmUpdateThumbnailProperties(q->thumb, &props);
            }
        }
        int n = int(shown.size());
        if (!n) {
            scroll = {};
            return;
        }
        if (style.grouped)
            collectGroups();
        restoreSelection(keep, 0);
        float reserved = style.previews() ? 166.f : 86.f;
        float gap = style.gap * k, top = (style.showBar() && !style.bar ? reserved : 42) * k,
              bottom = (style.showBar() && style.bar ? reserved : 44) * k;
        float h = H - top - bottom, margin = std::min(W * .07f, 1.7f * gap), width = W - 2 * margin;
        int total = groups.empty() ? n : int(groups.size());
        int across = std::max(1, int(width / (260 * k)));
        if (!groups.empty())
            horizontal = false;
        if (horizontal)
            scrollMax = std::max(0.f, n * 260 * k - width);
        else
            scrollMax = std::max(
                0.f, ((total + (style.layout == 2 ? 1 : across) - 1) / (style.layout == 2 ? 1 : across)) *
                             178 * k -
                         h);
        if (horizontal)
            width += scrollMax;
        else
            h += scrollMax;
        scroll.p = std::clamp(scroll.p, 0.f, scrollMax);
        scroll.target = std::clamp(scroll.target, 0.f, scrollMax);
        if (!groups.empty()) {
            snapTitle = option(L"General", L"English", 0) ? L"Snap group   ·   " : L"贴靠组   ·   ";
            arrangeGroups(margin, top, width, std::max(1.f, h));
            reflow = {animate ? 0.f : 1.f, 0, 1};
            return;
        }
        int cols = std::clamp(int(std::round(sqrt(n * width / h / 1.55f))), 1, n);
        if (style.layout == 0 || style.layout == 4) {
            double best = -1;
            for (int r = 1; r <= std::min(n, 32); r++) {
                float height = h / r;
                float cap = height - std::min(gap, height * .24f) -
                            (style.titles ? std::min(36 * k, height * .24f) : 0);
                double score = 0;
                for (int j = 0; j < r; j++) {
                    int begin = n * j / r, end = n * (j + 1) / r;
                    float sum = 0;
                    for (int i = begin; i < end; i++)
                        sum += shown[i]->ratio;
                    float rh = std::min(cap, (width - std::min(gap * (end - begin), width * .24f)) / sum);
                    score += rh * rh * sum;
                }
                if (score > best) {
                    best = score;
                    cols = (n + r - 1) / r;
                }
            }
        }
        if (style.layout == 1)
            cols = n;
        if (style.layout == 2)
            cols = 1;
        int rows = (n + cols - 1) / cols;
        float ch = h / rows, cw = width / cols;
        float header = style.titles ? std::min(36 * k, ch * .24f) : 0;
        float gx = std::min(gap, cw * .24f), gy = std::min(gap, ch * .24f);
        std::vector<float> levels(cols, top);
        for (int row = 0; row < rows; row++) {
            int first = row * n / rows, count = (row + 1) * n / rows - first;
            float sum = 0;
            for (int j = 0; j < count; j++)
                sum += shown[first + j]->ratio;
            float rowHeight = std::min(ch - gy - header, (width - count * gx) / sum);
            bool flex = style.layout == 0 || style.layout == 4;
            float x = margin + (width - (flex ? rowHeight * sum + count * gx : count * cw)) * .5f;
            for (int j = 0; j < count; j++) {
                auto &a = *shown[first + j];
                float rh = flex ? rowHeight : std::min((cw - gx) / a.ratio, ch - header - gy);
                float rw = rh * a.ratio, cell = flex ? rw + gx : cw;
                float y = top + row * ch + (ch - rh - header) * .5f;
                if ((!style.cards || style.layout == 4) && flex && n > 1) {
                    float size = .84f + .15f * float((first + j + 2) % 3) / 2;
                    rw *= size;
                    rh *= size;
                    y = top + row * ch + gy * .5f +
                        ((j + row) % 2 ? .85f : .15f) * std::max(0.f, ch - gy - header - rh);
                }
                a.prior = a.content;
                a.to = {x + (cell - rw) / 2, y + (style.above() ? header : 0), rw, rh};
                if (style.layout == 3) {
                    int c = int(std::min_element(levels.begin(), levels.end()) - levels.begin());
                    a.to.x = margin + c * cw + (cw - rw) / 2;
                    a.to.y = levels[c] + gy / 2 + (style.above() ? header : 0);
                    levels[c] += rh + gy + header;
                }
                if (!a.prior.w)
                    a.prior = a.to;
                x += cell;
            }
        }
        if (style.layout == 3) {
            float scale = std::min(1.f, h / (*std::max_element(levels.begin(), levels.end()) - top));
            for (auto p : shown) {
                p->to.y = top + (p->to.y - top) * scale;
                p->to.x += p->to.w * (1 - scale) / 2;
                p->to.w *= scale;
                p->to.h *= scale;
            }
        }
        reflow = {animate ? 0.f : 1.f, 0, 1};
    }
#include "dismiss.hpp"
    bool promote(HWND h) {
        if (visible || !prepared || !h)
            return false;
        DWORD pid{};
        DWORD thread = GetWindowThreadProcessId(h, &pid);
        auto it = std::find_if(items.begin(), items.end(), [&](auto &q) {
            return q->hwnd == h && q->ownerPid == pid && q->ownerThread == thread;
        });
        if (it == items.end())
            return false;
        std::rotate(items.begin(), it, it + 1);
        return true;
    }
    GUID newDesk{};
    float insertion = 1;
    void trimIdle() {
        if (visible || !gpu.dev)
            return;
        mini.clear();
        gpu.images.clear();
        gpu.suspend();
        com_ptr<ID2D1Device> d2;
        gpu.ctx->GetDevice(d2.put());
        if (d2)
            d2->ClearResources(0);
        if (auto dx = gpu.dev.try_as<IDXGIDevice3>())
            dx->Trim();
    }
    void warm() {
        if (visible)
            return;
        quickReuseUntil = 0;
        POINT pt;
        GetCursorPos(&pt);
        GetMonitorInfo(MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY), &monitor);
        auto r = monitor.rcWork;
        W = float(r.right - r.left);
        H = float(r.bottom - r.top);
        SetWindowPos(w, HWND_TOPMOST, r.left, r.top, int(W), int(H), SWP_NOACTIVATE);
        k = GetDpiForWindow(w) / 96.f;
        if (gpu.width != UINT(W) || gpu.height != UINT(H) || gpu.dpi != k) {
            items.clear();
            shown.clear();
            focus.reset();
            gpu = {};
            gpu.init(w, UINT(W), UINT(H), k);
        }
        style.load(false);
        style.sort = 0;
        shell.sync();
        enumerate();
        mini.clear();
        if (style.material == 7 && shell.current >= 0)
            gpu.picture(shell.walls[shell.current], gpu.width);
        if (!focus.window && !layerFailed) {
            try {
                focus.init(w, gpu);
            } catch (...) {
                focus.reset();
                layerFailed = true;
            }
        }
        prepared = true;
        SetTimer(w, 50, 8000, nullptr);
    }
    bool opening = false;
    float enterTime = 0;
    bool closing = false, externalExit = false;
    float exitDuration = 0, exitTime = 0, exitStart = 1;
    GUID exitDesktop{};
    void interruptExit() {
        if (closing)
            focus.conceal();
        closing = externalExit = false;
        if (visible && !activate)
            commitForeground = nullptr;
        exitDesktop = {};
    }
    void open(bool a, bool manual = false) {
        restoringTiles.clear();
        quickReuseUntil = 0;
        keyboardOwnsSelection();
        pending = nullptr;
        KillTimer(w, 47);
        interruptExit();
        if (switching) {
            desktopGoal = -1;
            hide();
        }
        if (visible && alt == a) {
            progress.target = 1;
            activate = nullptr;
            queue();
            return;
        }
        alt = a;
        blockAltRelease = false;
        afterDesktop = nullptr;
        scroll = {};
        firstTab = 0;
        wheelCarry = barCarry = 0;
        style.load(a);
        readFluent();
        filter.clear();
        activate = nullptr;
        desktopGoal = -1;
        slide = {};
        POINT pt;
        GetCursorPos(&pt);
        GetMonitorInfo(MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY), &monitor);
        auto r = monitor.rcWork;
        W = float(r.right - r.left);
        H = float(r.bottom - r.top);
        SetWindowPos(w, HWND_TOPMOST, r.left, r.top, int(W), int(H), SWP_NOACTIVATE);
        k = GetDpiForWindow(w) / 96.f;
        if (gpu.width != UINT(W) || gpu.height != UINT(H) || gpu.dpi != k) {
            items.clear();
            shown.clear();
            prepared = false;
            focus.reset();
            gpu = {};
            gpu.init(w, UINT(W), UINT(H), k);
        }
        int cachedDesktop = shell.current;
        auto cachedIds = shell.ids;
        shell.sync();
        if (!prepared || cachedDesktop != shell.current || cachedIds != shell.ids) {
            enumerate();
            mini.clear();
        } else {
            std::erase_if(items, [](auto &a) { return !IsWindow(a->hwnd) || !IsWindowVisible(a->hwnd); });
            if (style.sort)
                std::stable_sort(items.begin(), items.end(), [&](auto &a, auto &b) {
                    return style.sort == 1 ? a->app < b->app : a->name < b->name;
                });
        }
        if (style.previews() && mini.empty())
            miniatures();
        else if (!style.previews())
            mini.clear();
        wchar_t path[MAX_PATH]{};
        GetPrivateProfileString(a ? L"Alt" : L"Win", L"Picture", L"", path, MAX_PATH, ini.c_str());
        imagePath = path;
        prepared = false;
        moving = dropDesk = -1;
        if (style.origin)
            refreshSources();
        layout(false);
        auto foreground = GetForegroundWindow();
        restoreSelection(foreground, 0);
        if (a && !manual && chosen() == foreground)
            next(1);
        // Assign exposed windows to nearby slots in Overview. Preserve Alt+Tab cycle order.
        if (style.origin && groups.empty() && !alt && !style.sort && shown.size() > 1) {
            auto current = shown[selected];
            std::vector<bool> taken(shown.size());
            std::vector<Item *> slots(shown.size());
            for (auto item : shown)
                if (!item->concealed) {
                    float best = 1e9f;
                    size_t dest = 0;
                    for (size_t j = 0; j < shown.size(); j++)
                        if (!taken[j]) {
                            auto box = shown[j]->to;
                            float dx = (item->from.x + item->from.w * .5f - box.x - box.w * .5f) / W;
                            float dy = (item->from.y + item->from.h * .5f - box.y - box.h * .5f) / H;
                            float cost = dx * dx + dy * dy;
                            for (size_t t = 0; t < slots.size(); t++)
                                if (taken[t]) {
                                    float sep = std::hypot((shown[t]->to.x - box.x) / W,
                                                           (shown[t]->to.y - box.y) / H);
                                    cost += .06f * std::max(0.f, 1 - sep * 3);
                                }
                            if (cost < best) {
                                dest = j;
                                best = cost;
                            }
                        }
                    slots[dest] = item;
                    taken[dest] = true;
                }
            size_t pos = 0;
            for (auto item : shown)
                if (item->concealed) {
                    while (slots[pos])
                        ++pos;
                    slots[pos] = item;
                }
            for (size_t i = 0; i < slots.size(); i++) {
                auto it = std::find_if(items.begin() + i, items.end(),
                                       [&](auto &q) { return q.get() == slots[i]; });
                if (it != items.end())
                    std::iter_swap(items.begin() + i, it);
            }
            layout(false);
            selected = int(std::find(shown.begin(), shown.end(), current) - shown.begin());
        }
        revealSelected();
        scroll.p = scroll.target;
        progress = {0, 0, 1};
        opening = !manual;
        enterTime = 0;
        visible = true;
        last = Clock::now();
        queue();
        SetTimer(w, 42, 750, nullptr);
    }
    void close(bool commit, bool taskbar = false) {
        if (launching) {
            hide();
            return;
        }
        if (closing && !taskbar)
            return;
        if (returning) {
            hide();
            return;
        }
        if (!visible)
            return;
        if (switching) {
            desktopGoal = -1;
            hide();
            return;
        }
        if (quickActive) {
            finishQuick(commit);
            return;
        }
        moving = dropDesk = -1;
        activate = commit ? chosen() : nullptr;
        if (activate && activate == dismiss.hwnd)
            activate = nullptr;
        if (activate) {
            auto target = shown[selected];
            DWORD pid{};
            auto tid = GetWindowThreadProcessId(activate, &pid);
            if (!tid || pid != target->ownerPid || tid != target->ownerThread)
                activate = nullptr;
        }
        for (auto q : shown)
            q->exitAnchor = q->content;
        opening = false;
        closing = true;
        externalExit = taskbar;
        if (taskbar)
            exitDesktop = {};
        exitTime = 0;
        exitStart = std::clamp(progress.p, 0.f, 1.f);
        exitDuration = style.speed <= 0
                           ? 0.f
                           : std::clamp((taskbar ? .155f : .255f) * 28.f / style.speed, .14f, .38f) *
                                 std::max(.4f, exitStart);
        last = Clock::now();
        progress.v = 0;
        progress.target = 0;
        if (activate)
            exitDuration = std::min(exitDuration, alt ? .115f : .19f);
        commitForeground = GetForegroundWindow();
        // Transfer an actual click while this window still owns the foreground.
        // Keep the live DWM preview on top for the remainder of its transition.
        if (activate && IsWindowEnabled(activate))
            focusTarget(activate);
        if (activate && exitDuration && exitStart > .6f) {
            auto q = shown[selected];
            RECT r{};
            if (IsIconic(activate)) {
                WINDOWPLACEMENT placement{sizeof placement};
                if (GetWindowPlacement(activate, &placement)) {
                    r = placement.rcNormalPosition;
                    OffsetRect(&r, monitor.rcWork.left - monitor.rcMonitor.left,
                               monitor.rcWork.top - monitor.rcMonitor.top);
                    if (placement.flags & WPF_RESTORETOMAXIMIZED)
                        r = monitor.rcWork;
                }
            } else
                GetWindowRect(activate, &r);
            RECT clipped{};
            if (IntersectRect(&clipped, &r, &monitor.rcWork)) {
                q->from = {float(r.left - monitor.rcWork.left), float(r.top - monitor.rcWork.top),
                           float(r.right - r.left), float(r.bottom - r.top)};
                q->concealed = false;
                q->raise(w);
            }
        }
        dragging = false;
        gesture = 0;
        queue();
    }
    GUID requested{};
    HRESULT lastSwitch = S_OK;
    int verifyAttempts = 0;
    bool verifying = false, verifyExpired = false;
    ULONGLONG verifyUntil = 0;
    GUID switchFrom{};
    DWORD switchInput{};
    bool retried = false;
    ULONGLONG retryAt = 0;
    void requestDesktop(GUID id) {
        KillTimer(w, 47);
        pending = nullptr;
        switchFrom = shell.current >= 0 ? shell.ids[shell.current] : GUID_NULL;
        LASTINPUTINFO info{sizeof info};
        GetLastInputInfo(&info);
        switchInput = info.dwTime;
        retried = false;
        retryAt = GetTickCount64() + 350;
        afterDesktop = nullptr;
        KillTimer(w, 46);
        verifying = verifyExpired = false;
        requested = id;
        prepared = false;
        verifyAttempts = 0;
        lastSwitch = shell.selectDesktop(id);
        verifying = true;
        verifyUntil = GetTickCount64() + 2400;
        SetTimer(w, 46, 80, nullptr);
    }
    void checkDesktop() {
        if (!verifying)
            return;
        // Read just the current GUID. A poll must never rebuild the live gesture's desktop list.
        com_ptr<Space> space;
        GUID current{};
        if (shell.m && SUCCEEDED(shell.m->Current(space.put())) && space && SUCCEEDED(space->Id(&current)) &&
            current == requested) {
            KillTimer(w, 46);
            verifying = false;
            if (!visible)
                shell.sync();
            else if (switching) {
                auto it = std::find(shell.ids.begin(), shell.ids.end(), current);
                if (it != shell.ids.end())
                    shell.current = int(it - shell.ids.begin());
            }
            lastSwitch = S_OK;
            if (afterDesktop && !visible) {
                DWORD pid{};
                auto tid = GetWindowThreadProcessId(afterDesktop, &pid);
                if (tid && tid == afterThread && pid == afterPid) {
                    focusTarget(afterDesktop);
                }
            }
            afterDesktop = nullptr;
            if (!visible)
                SetTimer(w, 44, 30, nullptr);
        } else if (!retried && !visible && GetTickCount64() >= retryAt && GetTickCount64() < verifyUntil) {
            retried = true;
            LASTINPUTINFO info{sizeof info};
            // Retry the same GUID once only if Explorer still shows the source.
            // Never override a new desktop choice or newer user input.
            DesktopShell fresh;
            if (SUCCEEDED(fresh.connect()) && SUCCEEDED(fresh.sync()) &&
                fresh.ids[fresh.current] == switchFrom && switchFrom != requested &&
                std::find(fresh.ids.begin(), fresh.ids.end(), requested) != fresh.ids.end() &&
                GetLastInputInfo(&info) && info.dwTime == switchInput && !visible) {
                shell = std::move(fresh);
                lastSwitch = shell.selectDesktop(requested);
            }
        } else if (++verifyAttempts && GetTickCount64() >= verifyUntil) {
            verifying = false;
            verifyExpired = true;
            ++desktopTimeouts;
            afterDesktop = nullptr;
            KillTimer(w, 46);
            if (SUCCEEDED(lastSwitch))
                lastSwitch = E_FAIL;
        }
    }
    void clickDesktop(GUID id) {
        activate = nullptr;
        desktopGoal = -1;
        if (!switching && visible) {
            exitDesktop = id;
            close(false);
            return;
        }
        if (switching && beginDesktopSlide(id))
            return;
        hide();
        requestDesktop(id);
    }
    HWND pending{}, previousForeground{}, commitForeground{};
    DWORD focusTime{}, focusPid{}, focusThread{};
    ULONGLONG focusDeadline{};
    int attempts{};
    unsigned focusMisses{};
    HRESULT lastActivation = S_FALSE;
    void cancelFocus() {
        pending = nullptr;
        KillTimer(w, 47);
    }
    void retryFocus() {
        DWORD pid{};
        HWND current = GetForegroundWindow();
        LASTINPUTINFO info{sizeof info};
        GetLastInputInfo(&info);
        if (pending && GetTickCount64() > focusDeadline && current != pending && info.dwTime == focusTime)
            ++focusMisses;
        if (!pending || (visible && !launching && !closing) ||
            GetWindowThreadProcessId(pending, &pid) != focusThread || pid != focusPid ||
            !IsWindowVisible(pending) || GetTickCount64() > focusDeadline ||
            (current == pending && !IsIconic(pending)) || info.dwTime != focusTime ||
            (current && current != previousForeground && current != w && current != pending)) {
            cancelFocus();
            return;
        }
        // Never reissue a restore or change the destination to a sibling.
        if (!IsIconic(pending) && attempts < 4 && current != pending) {
            ++attempts;
            SetForegroundWindow(pending);
            if (attempts == 2 && GetForegroundWindow() == current && IsWindowEnabled(pending) &&
                GetAncestor(pending, GA_ROOTOWNER) == pending && GetLastActivePopup(pending) == pending)
                lastActivation = shell.activateView(pending);
        }
    }
    void focusTarget(HWND target) {
        cancelFocus();
        if (!target || !IsWindowVisible(target))
            return;
        DWORD pid{};
        if (!GetWindowThreadProcessId(target, &pid))
            return;
        if (!IsWindowEnabled(target)) {
            HWND popup = GetLastActivePopup(target);
            DWORD popupPid{};
            GetWindowThreadProcessId(popup, &popupPid);
            if (!popup || popupPid != pid ||
                GetAncestor(popup, GA_ROOTOWNER) != GetAncestor(target, GA_ROOTOWNER) ||
                !IsWindowEnabled(popup) || !IsWindowVisible(popup))
                return;
            target = popup;
        }
        previousForeground = GetForegroundWindow();
        focusThread = GetWindowThreadProcessId(target, &focusPid);
        if (!focusThread || focusPid != pid)
            return;
        LASTINPUTINFO info{sizeof info};
        GetLastInputInfo(&info);
        focusTime = info.dwTime;
        focusDeadline = GetTickCount64() + 480;
        pending = target;
        attempts = 1;
        if (IsIconic(target))
            ShowWindowAsync(target, SW_RESTORE);
        else if (previousForeground != target)
            SetForegroundWindow(target);
        if (GetForegroundWindow() == target && !IsIconic(target))
            cancelFocus();
        else
            SetTimer(w, 47, 32, nullptr);
    }
    void hide() {
        restoringTiles.clear();
        launching = false;
        KillTimer(w, 51);
        SetTimer(w, 50, 8000, nullptr);
        if (dismiss.hwnd) {
            dismiss.post();
            KillTimer(w, 48);
            dismiss = {};
        }
        GUID destination = exitDesktop;
        interruptExit();
        focus.conceal();
        if (previousMaterial != 0)
            backdrop(w, 0);
        previousMaterial = 0;
        auto fgNow = GetForegroundWindow();
        if (activate && destination == GUID_NULL && desktopGoal < 0 &&
            (!commitForeground || !fgNow || fgNow == commitForeground || fgNow == activate || fgNow == w)) {
            auto it = std::find_if(shown.begin(), shown.end(), [&](auto q) { return q->hwnd == activate; });
            DWORD pid{};
            auto thread = GetWindowThreadProcessId(activate, &pid);
            if (it != shown.end() && (*it)->ownerPid == pid && (*it)->ownerThread == thread &&
                pending != activate)
                focusTarget(activate);
            else if (returning && thread)
                focusTarget(activate);
        }
        commitForeground = nullptr;
        if (destination != GUID_NULL && beginDesktopSlide(destination)) {
            KillTimer(w, 42);
            KillTimer(w, 81);
            shown.clear();
            tabs.clear();
            activate = nullptr;
            return;
        }
        ShowWindow(w, SW_HIDE);
        desktopSurface.reset();
        quickReuseUntil = quickActive && !remoteOnly && destination == GUID_NULL ? GetTickCount64() + 260 : 0;
        returning = false;
        stopRepeat();
        cancelHover();
        snapQuick = false;
        KillTimer(w, 81);
        clearPlate();
        quickActive = false;
        prepared = false;
        queued = false;
        KillTimer(w, 42);
        visible = false;
        switching = false;
        moving = dropDesk = -1;
        dragging = false;
        gesture = 0;
        SetTimer(w, 44, 260, nullptr);
        // Retain the compositor's thumbnail registrations until the hidden state has committed.
        shown.clear();
        tabs.clear();
        if (desktopGoal >= 0 && desktopGoal < int(tabIds.size())) {
            activate = nullptr;
            requestDesktop(tabIds[desktopGoal]);
        }
        desktopGoal = -1;
        if (destination != GUID_NULL)
            requestDesktop(destination);

        activate = nullptr;
    }
    void next(int d) {
        blockAltRelease = false;
        keyboardOwnsSelection();
        if (quickActive) {
            quickMove(d);
            return;
        }
        if (shown.empty())
            return;
        selected = (selected + int(shown.size()) + d) % int(shown.size());
        revealSelected();
        queue();
    }
    void arrow(int key) {
        blockAltRelease = false;
        keyboardOwnsSelection();
        bool sideways = key == VK_LEFT || key == VK_RIGHT;
        int sign = (key == VK_LEFT || key == VK_UP) ? -1 : 1;
        if (quickActive) {
            quickMove(sign);
            return;
        }
        if (!chosen())
            return;
        // Navigate by final card centers so intermediate animation frames never
        // change the destination. Prefer the closest row/column in the requested direction.
        auto src = shown[selected]->to;
        float best = 1e30f;
        int target = selected;
        for (int i = 0; i < int(shown.size()); i++) {
            auto dst = shown[i]->to;
            float x = dst.x - src.x + (dst.w - src.w) * .5f, y = dst.y - src.y + (dst.h - src.h) * .5f;
            float along = sign * (sideways ? x : y), across = std::abs(sideways ? y : x);
            if (along < .5f * (sideways ? std::min(src.w, dst.w) : std::min(src.h, dst.h)))
                continue;
            float score = along + across * 2.5f;
            if (score < best) {
                best = score;
                target = i;
            }
        }
        selected = target;
        revealSelected();
        queue();
    }
    bool switching = false;
    int slideBase = 0;
    unsigned desktopTimeouts = 0;
    int logicalDesktop() const {
        if (verifying) {
            auto it = std::find(shell.ids.begin(), shell.ids.end(), requested);
            if (it != shell.ids.end())
                return int(it - shell.ids.begin());
        }
        return shell.current;
    }
    // Source and destination clipping must advance together as the seam crosses each window.
    bool drawDesktopWindow(Mini &m, Box page, float opacity) {
        auto r = m.q->from;
        Box z{page.x + page.w * r.x, page.y + page.h * r.y, page.w * r.w, page.h * r.h};
        RECT dst = z.pixels(), clipped{}, bounds{0, 0, LONG(W), LONG(H)};
        bool visibleNow = opacity > .005f && IntersectRect(&clipped, &bounds, &dst);
        if (!visibleNow && !m.onScreen)
            return false;
        DWM_THUMBNAIL_PROPERTIES props{};
        props.dwFlags = DWM_TNP_VISIBLE;
        props.fVisible = visibleNow;
        if (visibleNow) {
            props.dwFlags |= DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_OPACITY;
            props.rcDestination = clipped;
            props.opacity = BYTE(opacity * 255);
            auto src = m.crop;
            auto x = [&](LONG v) {
                return src.left + MulDiv(v - dst.left, src.right - src.left, dst.right - dst.left);
            };
            auto y = [&](LONG v) {
                return src.top + MulDiv(v - dst.top, src.bottom - src.top, dst.bottom - dst.top);
            };
            props.rcSource = {x(clipped.left), y(clipped.top), x(clipped.right), y(clipped.bottom)};
        }
        m.onScreen = visibleNow;
        return SUCCEEDED(DwmUpdateThumbnailProperties(m.q->thumb, &props)) && visibleNow;
    }
    bool beginDesktopSlide(GUID id) {
        auto it = std::find(shell.ids.begin(), shell.ids.end(), id);
        if (style.speed <= 0 || it == shell.ids.end() || shell.current < 0 ||
            *it == shell.ids[logicalDesktop()])
            return false;
        int dest = int(it - shell.ids.begin());
        if (mini.empty())
            miniatures();
        for (auto &a : items)
            if (a->thumb) {
                DWM_THUMBNAIL_PROPERTIES p{};
                p.dwFlags = DWM_TNP_VISIBLE;
                DwmUpdateThumbnailProperties(a->thumb, &p);
            }
        focus.conceal();
        tabIds = shell.ids;
        for (auto &m : mini)
            m.onScreen = true;
        switching = visible = true;
        dragging = false;
        desktopGoal = dest;
        slideBase = logicalDesktop();
        slide = {0, 0, float(dest - slideBase)};
        progress = {1, 0, 1};
        last = Clock::now();
        queue();
        return true;
    }
    void renderSwitch(float dt) {
        if (!slide.step(dt, 32, 1.f) || std::abs(slide.p - slide.target) * W < .85f) {
            hide();
            return;
        }
        queue();
        auto &g = gpu;
        g.ctx->BeginDraw();
        g.ctx->Clear(ColorF(0u, 0));
        tabs.clear();
        int count = int(shell.ids.size());
        float cursor = std::clamp(float(slideBase) + slide.p, 0.f, float(count - 1));
        {
            g.ctx->Clear(ColorF(0x11151du, 1.f));
            for (int i = 0; i < count; i++) {
                float x = std::round((i - cursor) * W);
                Box page{x, 0, W, H};
                if (std::abs(x) < W)
                    g.cover(g.picture(shell.walls[i], g.width), page, 1);
                for (auto &m : mini)
                    if (m.id == shell.ids[i])
                        drawDesktopWindow(m, page, 1);
            }
        }
        g.finish();
        if (!IsWindowVisible(w))
            ShowWindow(w, SW_SHOWNOACTIVATE);
    }
#include "quick.hpp"
#include "return.hpp"
    void touch(int a, float delta, float velocity, bool end) {
        if (a != 1 && a != 3)
            return;
        if (!end && switching && !dragging)
            hide();
        if (a == 3) {
            quick(delta, end);
            return;
        }
        if (switching || moving >= 0)
            return;
        if (!dragging) {
            if (end || (!visible && a == 1 && delta < 0))
                return;
            interruptExit();
            if (!visible)
                open(false, true);
            activate = nullptr;
            desktopGoal = -1;
            dragging = true;
            gesture = a;
            opening = false;
            startProgress = progress.p;
            startIndex = selected;
        }
        if (a != gesture)
            return;
        float v = std::clamp(velocity, -5.f, 5.f);
        if (a == 1) {
            float position = VerticalMotion::direct(startProgress, delta);
            if (!end && position == progress.p && IsWindowVisible(w))
                return;
            progress.p = position;
            progress.v = 0;
            if (end) {
                progress.target = progress.p + .11f * v > .45f ? 1.f : 0.f;
                progress.v = v;
            }
        }
        if (end) {
            dragging = false;
            gesture = 0;
            last = Clock::now();
        }
        queue();
    }
    UINT surface() const { return quickLight ? 0xf7f7f7 : 0x202020; }
    UINT inkColor() const { return quickLight ? 0x191919 : 0xffffff; }
    void frame() {
        queued = false;
        if (!visible)
            return;
        gpu.resume();
        auto now = Clock::now();
        float dt = std::chrono::duration<float>(now - last).count();
        last = now;
        if (launching) {
            renderLaunch(dt);
            return;
        }
        if (returning) {
            renderReturn(dt);
            return;
        }
        if (quickActive) {
            renderQuick(dt);
            return;
        }
        if (switching) {
            renderSwitch(dt);
            return;
        }
        bool active = false;
        animateDismissal(dt);
        if (closing) {
            exitTime += std::min(.04f, dt);
            if (exitTime >= exitDuration || exitStart <= .004f) {
                hide();
                return;
            }
            float t = exitTime / exitDuration;
            progress.p = exitStart * (1 - overviewEase(focus.motion, t, true));
            active = true;
        } else if (!dragging) {
            if (opening && progress.target == 1 && style.speed > 0) {
                enterTime += std::min(.04f, dt);
                float t = std::min(1.f, enterTime / std::clamp(.32f * 28.f / style.speed, .18f, .54f));
                progress.p = overviewEase(focus.motion, t, false);
                opening = active = t < 1;
            } else {
                opening = false;
                active = progress.step(dt, style.speed, style.damping);
            }
            active |= slide.step(dt, style.speed, style.damping);
            if (style.speed > 0)
                active |= scroll.step(dt, 36, 1);
            else
                scroll.p = scroll.target;
            active |= reflow.step(dt, style.speed, style.damping);
            if (!progress.target && progress.p <= .028f) {
                hide();
                return;
            }
        }
        float p = std::clamp(progress.p, 0.f, 1.f);
        // Never present a blur-only surface at the closed end of a direct manipulation.
        // Keep the gesture alive while the fingers remain down so reversal still works.
        if (dragging && p <= .004f) {
            focus.conceal();
            ShowWindow(w, SW_HIDE);
            if (previousMaterial != 0) {
                backdrop(w, 0);
                previousMaterial = 0;
            }
            return;
        }
        int effect = (style.material >= 2 && style.material <= 4 && p < .105f) ? 0 : style.material;
        if (previousMaterial != effect) {
            BOOL dark = !quickLight;
            DwmSetWindowAttribute(w, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
            backdrop(w, effect);
            previousMaterial = effect;
        }
        UINT color = std::array<UINT, 4>{0x65d6ff, 0xbba1ff, 0xffad81, 0x64ecc3}[style.accent];
        auto &g = gpu;
        g.ctx->BeginDraw();
        g.ctx->Clear(ColorF(style.material == 4 ? surface() : 0x0c101c,
                            style.material == 4   ? style.opacity * .002f * p
                            : style.material == 0 ? 0
                            : style.material == 5 ? p
                                                  : style.opacity * .01f * p));
        if (style.material == 7 && shell.current >= 0) {
            g.cover(g.picture(shell.walls[shell.current], g.width), wallpaperArea(), p);
            g.box({0, 0, W, H}, 0, 0x101223, p * style.opacity * .01f);
        }
        if (style.material == 6) {
            g.cover(g.picture(imagePath, g.width), {0, 0, W, H}, p);
            g.box({0, 0, W, H}, 0, 0x0c101c, p * .01f * style.opacity);
        }

        float barAlpha = std::clamp((p - .12f) / .80f, 0.f, 1.f);
        barAlpha = barAlpha * barAlpha * (3 - 2 * barAlpha);
        RECT cardBounds{0, 0, LONG(W), LONG(H)};
        if (style.showBar() && shell.current >= 0) {
            float reserve = ((style.previews() ? 132.f : 39.f) + (style.bar ? 20.f : 23.f)) * k;
            LONG clip = LONG(reserve * barAlpha);
            if (style.bar)
                cardBounds.bottom -= clip;
            else
                cardBounds.top += clip;
        }
        g.ctx->PushAxisAlignedClip(RectF(0, float(cardBounds.top), W, float(cardBounds.bottom)),
                                   D2D1_ANTIALIAS_MODE_ALIASED);
        drawGroups(p, color);
        auto textLabel = [&](const wstring &text, Box box, float opacity, bool center = true) {
            if (box.w <= 0 || opacity <= 0)
                return;
            if (!focus.motion || box.h < 19 * k ||
                !xamlCaption(focus.motion, text.c_str(), box.x / k, (box.y + box.h * .5f) / k - 10, box.w / k,
                             inkColor(), center ? -opacity : opacity))
                g.label(text, box, opacity, center, inkColor());
        };
        for (int i = 0; i < int(shown.size()); i++) {
            auto &a = *shown[i];
            Box dest = a.to;
            if (horizontal)
                dest.x -= scroll.p;
            else
                dest.y -= scroll.p;
            auto b = mix(a.prior, dest, reflow.p);
            float opacity = 1;
            if (closing && activate && !externalExit && a.exitAnchor.w > 0) {
                float blend = std::clamp(p / std::max(.001f, exitStart), 0.f, 1.f);
                b = a.exitAnchor;
                if ((a.hwnd == activate && !a.concealed) ||
                    std::find(restoringTiles.begin(), restoringTiles.end(), a.hwnd) != restoringTiles.end()) {
                    b = mix(a.from, b, blend);
                } else {
                    opacity = blend * blend;
                    b = mix({b.x + .035f * b.w, b.y + .035f * b.h, .93f * b.w, .93f * b.h}, b, blend);
                }
            } else if (externalExit) {
                opacity = std::clamp(p / std::max(.01f, exitStart), 0.f, 1.f);
                b = mix({b.x + .05f * b.w, b.y + .08f * b.h, .90f * b.w, .90f * b.h}, b, opacity);
            } else if (!style.origin && !(closing && a.hwnd == activate)) {
                // Translate disjoint groups away from the centre so two windows on the same ray don't pile
                // up.
                float dx = b.x + b.w * .5f - W * .5f, dy = b.y + b.h * .5f - H * .5f;
                float sx = dx < 0 ? -1.f : 1.f, sy = dy < 0 ? -1.f : 1.f;
                float tx = dx * .24f, ty = dy * .24f;
                if (std::abs(dx) / W > std::abs(dy) / H)
                    tx += sx * (.50f * W + .42f * b.w) * style.travel;
                else
                    ty += sy * (.50f * H + .42f * b.h) * style.travel;
                Box src{b.x + tx + .08f * b.w, b.y + ty + .08f * b.h, .84f * b.w, .84f * b.h};
                b = mix(src, b, p);
            } else if (!a.concealed) {
                b = mix(a.from, b, p);
                opacity = 1.f;
            } else {
                // A minimized or fully obscured window has no visible start rect.
                float reveal = std::clamp((p - .40f) / .60f, 0.f, 1.f);
                opacity = reveal * reveal * (3 - 2 * reveal);
                b = mix({b.x + .08f * b.w, b.y + .08f * b.h, .84f * b.w, .84f * b.h}, b, reveal);
            }
            if (i == moving) {
                b = grip;
                b.x += dragX;
                b.y += dragY;
            }
            if (closing && !externalExit)
                opacity *= std::clamp(p * (a.hwnd == activate ? 9.f : 3.f), 0.f, 1.f);
            if (dismiss.hwnd == a.hwnd) {
                float t = overviewEase(focus.motion, dismiss.phase, true);
                b = mix(b, {b.x + .15f * b.w, b.y + .15f * b.h - 18 * k, .70f * b.w, .70f * b.h}, t);
                opacity *= 1 - t;
            }
            a.content = b;
            bool sel = i == selected;
            float alpha = std::clamp((p - .68f) / .32f, 0.f, 1.f) * opacity;
            float title = style.titles ? std::min(32 * k, b.h * .32f) : 0;
            bool attached = style.caption == 1;
            Box tile{b.x - 2 * k, b.y - 2 * k - (attached && style.above() ? title : 0), b.w + 4 * k,
                     b.h + 4 * k + (attached ? title : 0)};
            a.closeHit = {};
            a.labelBox = {};
            a.hit = b;
            float radius = std::min(style.round * k, b.h * .18f);
            if (alpha > 0 && b.y + b.h > cardBounds.top && b.y < cardBounds.bottom && b.x + b.w > 0 &&
                b.x < W) {
                for (int j = 3; j > 0; j--) {
                    float f = j * 2 * k;
                    g.box({tile.x - f, tile.y - f * .2f, tile.w + 2 * f, tile.h + 1.6f * f}, radius + f, 0,
                          .08f * alpha);
                }
                if (style.cards && style.layout != 4) {
                    g.box(tile, radius, surface(), (style.material == 4 ? .44f : .72f) * alpha);
                    g.box(tile, radius, sel ? color : 0xffffff, (sel ? .96f : .16f) * alpha, sel ? 2 * k : k);
                } else if (sel) {
                    g.box({b.x + b.w * .5f - 15 * k, b.y + b.h + 2 * k, 30 * k, 3 * k}, 1.5f * k, quickAccent,
                          alpha);
                }
                if (title > 10 * k) {
                    float gap = attached ? 0.f : 4 * k;
                    Box caption{b.x, style.above() ? b.y - title - gap : b.y + b.h + gap, b.w, title};
                    a.labelBox = caption;
                    if (style.caption == 0 || !style.cards || style.layout == 4)
                        g.box(caption, style.caption == 0 ? title * .5f : 6 * k, surface(), .67f * alpha);
                    float icon =
                        (a.icon && style.icons && caption.w > 64 * k) ? std::min(title * .78f, 20 * k) : 0;
                    if (icon)
                        g.cover(a.icon.get(), {caption.x + 6 * k, caption.y + (title - icon) / 2, icon, icon},
                                alpha);
                    float closeWidth =
                        style.closeButton && style.above() && caption.w >= 52 * k ? 30 * k : 0.f;
                    bool labelVisible =
                        caption.y >= cardBounds.top && caption.y + caption.h <= cardBounds.bottom &&
                        (moving < 0 || i == moving || caption.y + caption.h < grip.y + dragY ||
                         caption.y > grip.y + dragY + grip.h || caption.x + caption.w < grip.x + dragX ||
                         caption.x > grip.x + dragX + grip.w);
                    if (labelVisible)
                        textLabel(a.name,
                                  {caption.x + 10 * k + icon, caption.y,
                                   caption.w - 18 * k - icon - closeWidth, title},
                                  alpha, !attached);
                    if (closeWidth && labelVisible) {
                        a.closeHit = {caption.x + caption.w - closeWidth, caption.y, closeWidth, title};
                        textLabel(L"×", a.closeHit, alpha);
                    }
                    a.hit.h += title + gap;
                    if (style.above())
                        a.hit.y = caption.y;
                }
                if (!a.thumb)
                    g.label(a.app, b, alpha);
            }
            if (style.closeButton && !style.above() && alpha > .3f && b.w > 58 * k && b.h > 36 * k &&
                b.y >= cardBounds.top && b.y + 30 * k <= cardBounds.bottom && moving < 0) {
                a.closeHit = {b.x + b.w - 29 * k, b.y + 2 * k, 27 * k, 27 * k};
                if (!xamlClose(focus.motion, a.closeHit.x / k, a.closeHit.y / k, alpha))
                    textLabel(L"×", a.closeHit, alpha);
            }
            if (a.hwnd == dismiss.hwnd) {
                a.hit = {};
                a.closeHit = {};
            }
            if (!closing && !dragging && moving < 0) {
                float low = std::max(a.hit.y, float(cardBounds.top)),
                      high = std::min(a.hit.y + a.hit.h, float(cardBounds.bottom));
                a.hit.y = low;
                a.hit.h = std::max(0.f, high - low);
            }
            if (a.thumb) {
                DWM_THUMBNAIL_PROPERTIES prop{};
                prop.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_OPACITY | DWM_TNP_VISIBLE;
                prop.rcDestination = b.pixels();
                prop.opacity = BYTE(opacity * 255);
                prop.fVisible = b.w > 1 && b.h > 1 && prop.opacity > 0;
                a.crop(prop, cardBounds);
                DwmUpdateThumbnailProperties(a.thumb, &prop);
            }
        }
        g.ctx->PopAxisAlignedClip();
        tabs.clear();
        tabClose.clear();
        tabIds = shell.ids;
        if (style.showBar() && shell.current >= 0) {
            int n = int(shell.names.size());
            bool miniBar = style.previews();
            tabCapacity = std::max(1, int(W * .90f / (124 * k)) - 1);
            firstTab = std::clamp(firstTab, 0, std::max(0, n - tabCapacity));
            if (!insertion)
                firstTab = std::max(0, n - tabCapacity);
            int count = std::min(tabCapacity, n);
            float tw = std::min((miniBar ? 180 : 148) * k, W * .90f / (count + 1)),
                  th = miniBar ? 132 * k : 39 * k, sy = style.bar ? H - th - 15 * k : 18 * k;
            sy += (style.bar ? 1 : -1) * (th + (style.bar ? 20.f : 23.f) * k) * (1 - barAlpha);
            if (insertion < 1) {
                insertion = style.speed > 0 ? std::min(1.f, insertion + std::min(.04f, dt) / .24f) : 1.f;
                if (insertion < 1)
                    queue();
            }
            float grow = insertion >= 1 ? 1.f : overviewEase(focus.motion, insertion, false);
            float slots = count + grow;
            float left = (W - slots * tw) / 2;
            g.box({left - 6 * k, sy - 5 * k, slots * tw + 12 * k, th + 10 * k}, 16 * k, surface(),
                  (style.material == 4 ? .52f : .77f) * barAlpha);
            for (int i = 0; i <= n; i++) {
                bool adding = i < n && shell.ids[i] == newDesk && grow < 1;
                float shift = i == n ? (1 - grow) * tw : 0;
                tabClose.push_back({});
                if (i < n && (i < firstTab || i >= firstTab + count)) {
                    tabs.push_back({});
                    for (auto &m : mini)
                        if (m.id == shell.ids[i]) {
                            DWM_THUMBNAIL_PROPERTIES hideProps{DWM_TNP_VISIBLE};
                            DwmUpdateThumbnailProperties(m.q->thumb, &hideProps);
                        }
                    continue;
                }
                Box t{left + (i == n ? count : i - firstTab) * tw - shift, sy, tw, th};
                if (adding) {
                    t.y += (style.bar ? 1.f : -1.f) * 14 * k * (1 - grow);
                    g.box(t, 10 * k, color, .23f * grow * (1 - grow) * 4);
                }

                tabs.push_back(t);
                if (i == dropDesk)
                    g.box(t, 11 * k, color, .96f, 2 * k);
                if (i == shell.current) {
                    if (style.desktop == 2)
                        g.box({t.x + tw * .25f, t.y + th - 3 * k, tw * .5f, 3 * k}, 1.5f * k, color,
                              barAlpha);
                    else
                        g.box(t, 11 * k, color, .22f * barAlpha);
                }
                if (miniBar && i < n) {
                    Box b{t.x + 8 * k, t.y + 33 * k, tw - 16 * k, th - 42 * k};
                    g.box(b, 6 * k, 0x30333c, barAlpha * (adding ? grow : 1.f));
                    g.cover(g.picture(shell.walls[i], 440), b, barAlpha * (adding ? grow : 1.f));
                    if (i == shell.current)
                        g.box({t.x + tw * .38f, t.y + th - 5 * k, tw * .24f, 3 * k}, 2 * k, color, barAlpha);
                    if (moving < 0)
                        for (auto &m : mini)
                            if (m.id == shell.ids[i]) {
                                auto r = m.q->from;
                                Box z{b.x + b.w * r.x, b.y + b.h * r.y, b.w * r.w, b.h * r.h};
                                DWM_THUMBNAIL_PROPERTIES props{};
                                props.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_OPACITY | DWM_TNP_RECTDESTINATION;
                                props.rcDestination = z.pixels();
                                props.opacity = BYTE(255 * barAlpha);
                                props.fVisible = barAlpha > .1f;
                                m.q->crop(props, {0, 0, LONG(W), LONG(H)});
                                DwmUpdateThumbnailProperties(m.q->thumb, &props);
                            }
                    t.h = 32 * k;
                }
                if (i < n && n > 1 && tw > 60 * k) {
                    auto &box = tabClose.back();
                    box = {t.x + tw - 32 * k, t.y + 2 * k, 28 * k, 28 * k};
                    textLabel(L"×", box, barAlpha * .85f);
                    t.w -= 30 * k;
                }
                textLabel(i < n ? shell.names[i] : L"＋", t, barAlpha * (adding ? grow : 1.f));
            }
        }
        if (shown.empty())
            textLabel(L"没有匹配的窗口", {0, H / 2 - 20 * k, W, 40 * k}, p);
        if (!filter.empty()) {
            Box b{W * .35f, style.bar ? 0 : H - 40 * k, W * .3f, 38 * k};
            g.box(b, 14 * k, surface(), .74f * p);
            textLabel(filter, b, p);
        }
        g.finish();
        if (!IsWindowVisible(w))
            ShowWindow(w, SW_SHOWNOACTIVATE);
        if (overviewLabels(focus.motion)) {
            if (!IsWindowVisible(focus.window)) {
                RECT r{};
                GetWindowRect(w, &r);
                SetWindowPos(focus.window, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                             SWP_NOACTIVATE);
                focus.reveal();
            }
        }
        if (active)
            queue();
    }
};
