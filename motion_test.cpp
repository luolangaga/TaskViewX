#include "view.hpp"
#include <cstdio>
int main(int argc, char **argv) {
    std::string inspect = argc > 1 ? argv[1] : "";
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    Overview v;
    v.w = CreateWindowEx((inspect.starts_with("pixels") ? WS_EX_TOOLWINDOW : WS_EX_APPWINDOW) |
                             WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST,
                         L"STATIC", L"TaskViewX Motion Test", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                         GetModuleHandle(nullptr), nullptr);
    if (!v.w)
        return 1;
    v.shell.connect();
    v.warm();
    printf("Xaml=%d hr=%08lx\n", !!v.focus.motion, v.focus.motionStatus);
    fflush(stdout);
    if (inspect == "styles") {
        int combinations = 0;
        for (bool alt : {false, true}) {
            v.warm();
            v.open(alt, true);
            v.miniatures();
            v.progress = {1, 0, 1};
            if (v.shown.empty() || v.shell.current < 0)
                return 80;
            for (int cap = 0; cap < 4; cap++)
                for (int desk = 0; desk < 4; desk++)
                    for (int below : {0, 1})
                        for (int bottom : {0, 1}) {
                            auto &s = v.style;
                            s.cards = alt;
                            s.caption = cap;
                            s.titles = cap != 3;
                            s.desktop = desk;
                            s.below = below;
                            s.bar = bottom;
                            s.closeButton = bottom;
                            v.layout(false);
                            v.frame();
                            if ((desk == 3) != v.tabs.empty())
                                return 81;
                            if (desk != 3 && (v.tabs[0].y > v.H / 2) != bool(bottom))
                                return 82;
                            bool checked = false;
                            for (auto q : v.shown) {
                                auto label = q->labelBox;
                                if (!s.titles) {
                                    if (label.w || q->closeHit.w)
                                        return 83;
                                    continue;
                                }
                                if (label.w < 52 * v.k)
                                    continue;
                                if ((label.y > q->content.y) != bool(below))
                                    return 84;
                                if (!q->hit.has(label.x + 1, label.y + 1))
                                    return 85;
                                if (bool(q->closeHit.w) != bool(bottom))
                                    return 86;
                                if (desk != 3 && (bottom ? q->hit.y + q->hit.h > v.tabs[0].y
                                                         : q->hit.y < v.tabs[0].y + v.tabs[0].h))
                                    return 87;
                                checked = true;
                            }
                            if (s.titles && !checked)
                                return 88;
                            combinations++;
                        }
            v.hide();
        }
        printf("styles=%d caption placement, bar placement, visibility, close hit regions PASS\n",
               combinations);
        return 0;
    }
    if (inspect == "empty") {
        // Simulate no local candidates, retaining the actual Shell and other desktops.
        v.items.clear();
        v.quick(-.28f, false);
        v.frame();
        printf("remote candidates=%zu visible previews=%d desktopMode=%d\n", v.shown.size(), v.quickDrawn,
               v.quickDesktop);
        if (!v.quickActive || !v.quickDesktop || v.shown.empty() || !v.quickDrawn)
            return 39;
        for (auto i : v.shown)
            if (i->desktop == GUID_NULL || i->desktop == v.shell.ids[v.shell.current])
                return 40;
        v.quick(0, true);
        puts("only remote windows, cancel without changing desktop PASS");
        return 0;
    }
    if (inspect.starts_with("pixels")) {
        static unsigned activated[2]{};
        WNDCLASS wc{};
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpszClassName = L"TaskViewX.ColorFixture";
        wc.lpfnWndProc = [](HWND h, UINT msg, WPARAM a, LPARAM b) -> LRESULT {
            auto index = GetWindowLongPtr(h, GWLP_USERDATA);
            if (msg == WM_ACTIVATE && LOWORD(a) != WA_INACTIVE)
                activated[index]++;
            if (msg == WM_PAINT) {
                PAINTSTRUCT ps{};
                auto dc = BeginPaint(h, &ps);
                auto brush = CreateSolidBrush(index ? RGB(246, 80, 32) : RGB(26, 210, 142));
                FillRect(dc, &ps.rcPaint, brush);
                DeleteObject(brush);
                EndPaint(h, &ps);
                return 0;
            }
            return DefWindowProc(h, msg, a, b);
        };
        RegisterClass(&wc);
        auto work = v.monitor.rcWork;
        POINT center{(work.left + work.right) / 2, (work.top + work.bottom) / 2};
        HWND windows[2]{};
        for (int i = 1; i >= 0; --i) {
            auto h = windows[i] =
                CreateWindowEx(WS_EX_APPWINDOW, wc.lpszClassName, L"TaskViewX.FlashFixture",
                               WS_OVERLAPPEDWINDOW, center.x - 300 + i * 90, center.y - 230 + i * 40, 600,
                               460, nullptr, nullptr, wc.hInstance, nullptr);
            SetWindowLongPtr(h, GWLP_USERDATA, i);
            ShowWindow(h, i && inspect == "pixels-max" ? SW_SHOWMAXIMIZED : SW_SHOWNOACTIVATE);
            UpdateWindow(h);
        }
        SetWindowPos(windows[0], HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        DwmFlush();
        POINT old{};
        GetCursorPos(&old);
        if (GetAncestor(WindowFromPoint(center), GA_ROOT) != windows[0] || GetAsyncKeyState(VK_LBUTTON) < 0)
            return 144;
        SetCursorPos(center.x, center.y);
        POINT actual{};
        GetCursorPos(&actual);
        if (actual.x != center.x || actual.y != center.y ||
            GetAncestor(WindowFromPoint(actual), GA_ROOT) != windows[0])
            return 145;
        INPUT mouse[2]{};
        mouse[0].type = mouse[1].type = INPUT_MOUSE;
        mouse[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        mouse[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(2, mouse, sizeof(INPUT));
        for (int n = 0; n < 20; ++n) {
            MSG m{};
            while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE))
                DispatchMessage(&m);
            Sleep(3);
        }
        GetCursorPos(&actual);
        if (actual.x == center.x && actual.y == center.y)
            SetCursorPos(old.x, old.y);
        SetWindowPos(windows[0], HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        DwmFlush();
        printf("initialHit=%d\n", GetAncestor(WindowFromPoint(center), GA_ROOT) == windows[0]);
        if (GetAncestor(WindowFromPoint(center), GA_ROOT) != windows[0] ||
            GetForegroundWindow() != windows[0])
            return 146;
        auto isolate = [&] {
            v.shown.clear();
            v.items.clear();
            for (auto h : {windows[1], windows[0]}) {
                auto q = std::make_unique<Item>();
                q->hwnd = h;
                q->raise(v.w);
                v.items.push_back(std::move(q));
            }
            v.prepared = true;
        };
        auto pump = [&] {
            MSG msg{};
            while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
                DispatchMessage(&msg);
        };
        auto swap = v.gpu.swap.get();
        auto original = v.w;
        int bad = 0, samples = 0, otherColor = 0, beforeHide = 0;
        for (int pass = 0; pass < 2; pass++) {
            isolate();
            if (!v.startReturn(pass == 1))
                return 140;
            v.returnMotion(pass ? 1.f : -1.f, 0, true, false);
            auto start = Clock::now();
            activated[0] = activated[1] = 0;
            bool seen = false;
            while (Clock::now() - start < std::chrono::milliseconds(850)) {
                pump();
                if (v.returning && v.handoff > 0)
                    v.checkReturn();
                else if (v.queued)
                    v.frame();
                if (pass) {
                    auto dc = GetDC(nullptr);
                    auto pixel = GetPixel(dc, center.x, center.y);
                    ReleaseDC(nullptr, dc);
                    bool green = GetGValue(pixel) > 160 && GetRValue(pixel) < 75;
                    if (green)
                        seen = true;
                    if (seen) {
                        ++samples;
                        if (!green) {
                            ++bad;
                            if (GetRValue(pixel) > 185 && GetGValue(pixel) < 125)
                                ++otherColor;
                            if (v.visible)
                                ++beforeHide;
                        }
                    }
                }
                Sleep(5);
            }
            printf("restore=%d foregroundEvents=%u/%u overlaySame=%d swapSame=%d sampled=%d wrong=%d\n", pass,
                   activated[0], activated[1], original == v.w, swap == v.gpu.swap.get(), samples, bad);
        }
        printf("frontHit=%d fg=%d backZoom=%d frontIconic=%d\n",
               GetAncestor(WindowFromPoint(center), GA_ROOT) == windows[0],
               GetForegroundWindow() == windows[0], IsZoomed(windows[1]), IsIconic(windows[0]));
        bool preserved = GetForegroundWindow() == windows[0] &&
                         GetAncestor(WindowFromPoint(center), GA_ROOT) == windows[0] &&
                         !!IsZoomed(windows[1]) == (inspect == "pixels-max") && !activated[1] &&
                         v.w == original && v.gpu.swap.get() == swap;
        printf("corrections=%u preserved=%d\n", v.orderCorrections, preserved);
        for (auto h : windows)
            DestroyWindow(h);
        printf("otherColor=%d beforeHide=%d\n", otherColor, beforeHide);
        return samples > 10 && !bad && preserved ? 0 : 141;
    }
    if (inspect == "return") {
        auto make = [](int x) {
            HWND h = CreateWindowEx(WS_EX_APPWINDOW, L"STATIC", L"TaskViewX recall QA", WS_OVERLAPPEDWINDOW,
                                    x, 250, 520, 380, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
            ShowWindow(h, SW_SHOWNOACTIVATE);
            return h;
        };
        auto front = make(200), back = make(800), other = make(1400);
        ShowWindow(other, SW_SHOWMINNOACTIVE);
        auto isolate = [&] {
            v.shown.clear();
            v.items.clear();
            for (auto h : {front, back, other}) {
                auto q = std::make_unique<Item>();
                q->hwnd = h;
                q->raise(v.w);
                v.items.push_back(std::move(q));
            }
            v.prepared = true;
        };
        auto pump = [&] {
            for (int i = 0; i < 280 && (v.queued || (v.returning && v.handoff > 0)); i++) {
                MSG msg{};
                while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
                    DispatchMessage(&msg);
                if (v.returning && v.handoff > 0)
                    v.checkReturn();
                else
                    v.frame();
                Sleep(4);
            }
        };
        VerticalMotion gate;
        isolate();
        v.verticalInput(-.5f, 0, false, false, gate);
        if (!v.returning || v.transition.size() != 2)
            return 31;
        pump();
        v.verticalInput(-.02f, 0, true, false, gate);
        pump();
        if (v.visible || IsIconic(front) || IsIconic(back))
            return 32;
        puts("reverse down before release cancels PASS");
        for (bool once : {false, true}) {
            isolate();
            v.verticalInput(-.65f, 0, false, once, gate);
            v.verticalInput(-.65f, 0, true, once, gate);
            pump();
            printf("oneSwipe=%d hidden=%d/%d remembered=%zu\n", once, IsIconic(front), IsIconic(back),
                   v.history(v.returnId).list.size());
            if (v.visible || !IsIconic(front) || !IsIconic(back) || v.history(v.returnId).list.size() != 2)
                return 33;
            isolate();
            v.verticalInput(.7f, 0, false, once, gate);
            if (!v.restoreMode || !v.returning)
                return 34;
            v.verticalInput(.7f, 0, true, once, gate);
            pump();
            if (v.visible || IsIconic(front) || IsIconic(back) || !IsIconic(other))
                return 35;
            puts("restore both, leave previously minimized alone PASS");
            isolate();
            v.verticalInput(.65f, 0, false, once, gate);
            if (v.returning || !v.visible)
                return 36;
            v.verticalInput(.65f, 0, true, once, gate);
            v.hide();
            puts("next swipe up opens overview PASS");
        }
        for (auto h : {front, back, other})
            DestroyWindow(h);
        return 0;
    }
    v.touch(3, .04f, 0, false);
    if (!v.quickActive || v.shown.size() < 2)
        return 23;
    float one = 1 / v.quickScale;
    auto settle = [&]() {
        int tries = 0;
        while (v.queued && tries++ < 200) {
            v.frame();
            Sleep(3);
        }
        return !v.queued;
    };
    int origin = v.quickOrigin;
    v.quickStay = false;
    v.quick(0, false);
    settle();
    RECT bounds{};
    GetWindowRect(v.w, &bounds);
    printf("workArea=%d foregroundLayer=%d origin=%d\n", EqualRect(&bounds, &v.monitor.rcWork),
           !v.layerFailed && IsWindowVisible(v.focus.window), origin);
    if (v.layerFailed || !IsWindowVisible(v.focus.window) || !EqualRect(&bounds, &v.monitor.rcWork))
        return 27;
    if (inspect == "cross") {
        v.quick(one, false);
        settle();
        v.frame();
        fflush(stdout);
        auto deadline = GetTickCount64() + 9500;
        while (GetTickCount64() < deadline) {
            MSG msg{};
            while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            Sleep(10);
        }
        v.hide();
        return 0;
    }
    for (auto [raw, step] : std::vector<std::pair<float, int>>{
             {.49f, 0}, {.61f, 1}, {.51f, 1}, {.48f, 1}, {.39f, 0}, {1.f, 1}}) {
        v.quick(one * raw, false);
        if (!settle())
            return 28;
        printf("raw=%.2f chosen=%d ring=%.1f\n", raw, v.selected, v.ring.x);
        if (v.selected != origin + step || std::abs(v.ring.x - v.shown[v.selected]->hit.x) > 1.f)
            return 29;
    }
    int n = int(v.shown.size());
    if (v.holdDir)
        return 43;
    Sleep(v.quickDelay + 60);
    v.repeatTouch();
    if (v.selected != origin + 1 || !v.focus.motion || v.layerFailed)
        return 44;
    printf("single stop stable, width=%.0f slots=%d delay=%d rate=%d\n", v.quickWidth / v.k, v.quickSlots(),
           v.quickDelay, v.quickRate);
    if (n > v.quickSlots() && n - origin > v.edgeReach() + 2) {
        float edge = v.edgeReach();
        float extended = edge + .48f;
        v.quick(one * edge, false);
        settle();
        if (v.holdDir)
            return 45;
        v.quick(one * extended, false);
        settle();
        if (!v.holdDir)
            return 46;
        v.repeatTouch();
        if (v.repeating)
            return 47;
        Sleep(v.quickDelay + 10);
        v.repeatTouch();
        settle();
        if (v.selected != origin + int(edge) + 1)
            return 48;
        int base = v.interval(extended);
        float extreme = extended + 1.8f;
        v.quick(one * extreme, false);
        if (v.interval(extreme) >= base)
            return 49;
        int extremeInterval = v.interval(extreme);
        int stopped = v.selected;
        v.quick(one * (extreme - .12f), false);
        Sleep(base + 10);
        v.repeatTouch();
        settle();
        if (v.selected != stopped || v.holdDir)
            return 56;
        printf("edge extension delay PASS. regular=%dms extreme=%dms reverse stop index=%d\n", base,
               extremeInterval, stopped);
    }
    for (int dir : {-1, 1}) {
        float endRaw = dir * float(n + 20);
        v.quick(one * endRaw, false);
        settle();
        int endpoint = dir < 0 ? 0 : n - 1;
        if (v.selected != endpoint)
            return 71;
        v.quick(one * (endRaw - dir * .72f), false);
        settle();
        if (v.selected != endpoint - dir || fabs(v.ring.x - v.shown[v.selected]->hit.x) > 1)
            return 72;
    }
    puts("overshoot at both ends, reverse one slot PASS");
    v.quickStay = true;
    v.quick(0, true);
    settle();
    v.quickMove(n);
    settle();
    v.quickMove(1);
    settle();
    if (v.selected != n - 1)
        return 57;
    v.quickMove(-n);
    settle();
    v.quickMove(-1);
    settle();
    if (v.selected != 0 || !v.quickActive)
        return 58;
    printf("both endpoints clamped. live=%d windows=%d\n", v.quickDrawn, n);
    if (inspect == "quick") {
        fflush(stdout);
        Sleep(9000);
    }
    v.finishQuick(false);
    if (v.visible || IsWindowVisible(v.focus.window))
        return 50;
    if (inspect == "quick")
        return 0;
    for (bool alt : {false, true}) {
        v.warm();
        if (inspect == "desk" || inspect == "full") {
            v.slideOverride = inspect == "full" ? 1 : 0;
            if (v.shell.spaces.size() < 2)
                return 22;
            v.touch(4, inspect == "full" ? .5f : (v.shell.current == 0 ? -1.f : 1.f), 0, false);
            settle();
            printf("full=%d offset=%f tabs=%zu", v.fullSlide, v.slide.p, v.tabs.size());
            for (auto id : v.shell.ids) {
                int count = 0;
                for (auto &m : v.mini)
                    if (m.id == id && m.onScreen)
                        count++;
                printf(" visible=%d", count);
            }
            puts("");
            fflush(stdout);
            Sleep(10500);
            v.touch(4, 0, 0, false);
            v.touch(4, 0, 0, true);
            while (v.queued)
                v.frame();
            return 0;
        }
        v.open(alt, true);
        if (inspect == "fly")
            v.style.origin = false;
        if (v.shown.empty())
            return 2;
        Gesture input;
        auto sample = [&](float fraction) {
            input.feed(3, .5f, .75f - fraction * .28f, 7, GetTickCount64(), .28f,
                       [&](int a, float p, float speed, bool end) { v.touch(a, p, speed, end); });
            if (v.queued)
                v.frame();
            if (fabs(v.progress.p - fraction) > .0001f || v.queued || !v.dragging)
                return false;
            return true;
        };
        input.feed(3, .5f, .75f, 7, GetTickCount64(), .28f, [](int, float, float, bool) {});
        if (inspect == "origin" || inspect == "fly") {
            if (!sample(inspect == "fly" ? .63f : .27f))
                return 9;
            Sleep(4200);
            v.hide();
            return 0;
        }
        if (!sample(.25f) || !sample(.5f))
            return 3;
        std::vector<RECT> half;
        for (auto q : v.shown)
            half.push_back(q->hit.pixels());
        UINT before = 0, after = 0;
        v.gpu.swap->GetLastPresentCount(&before);
        Sleep(420);
        if (!sample(.5f))
            return 4;
        v.gpu.swap->GetLastPresentCount(&after);
        if (before != after)
            return 5;
        if (!sample(.75f) || !sample(.5f))
            return 6;
        for (size_t i = 0; i < half.size(); i++) {
            auto r = v.shown[i]->hit.pixels();
            if (!EqualRect(&r, &half[i]))
                return 7;
        }
        printf(
            "alt=%d cards=%d fromWindow=%d windows=%zu pause_420ms_extra_presents=%u reverse_geometry=PASS\n",
            alt, v.style.cards, v.style.origin, half.size(), after - before);
        if (!sample(1))
            return 10;
        if (v.shown.size() > 1) {
            auto selected = v.shown[0];
            auto start = selected->content;
            v.downX = start.x;
            v.downY = start.y;
            v.drag(0, v.downX + 220, v.downY + 145, -1);
            v.frame();
            if (fabs(selected->content.x - start.x - 220) > .01 ||
                fabs(selected->content.y - start.y - 145) > .01)
                return 11;
            if (inspect == "drag") {
                Sleep(4000);
                v.hide();
                return 0;
            }
            v.finishDrag(1);
            if (v.shown[1] != selected)
                return 12;
            printf("drag_delta=(220,145) reorder=PASS\n");
        }
        v.close(false);
        int closeFrames = 0;
        while (v.queued && closeFrames < 160) {
            v.frame();
            Sleep(3);
            ++closeFrames;
        }
        if (v.visible || (v.style.speed > 0 && closeFrames < 3))
            return 59;
        printf("exit frames=%d hidden=%d\n", closeFrames, !v.visible);
    }
    if (v.shell.spaces.size() > 1) {
        int original = v.shell.current;
        v.warm();
        float sign = original > 0 ? -1.f : 1.f;
        v.slideOverride = 0;
        for (auto [f, step] :
             std::vector<std::pair<float, int>>{{0.f, 0}, {.52f, 0}, {.65f, 1}, {.48f, 1}, {.38f, 0}}) {
            v.touch(4, -sign * f, 0, false);
            if (!settle())
                return 30;
            int dest = v.shell.current + step * int(sign);
            printf("desk raw=%.2f chosen=%d x=%.1f\n", f, v.deskPick, v.ring.x);
            if (v.deskPick != dest || std::abs(v.ring.x - v.tabs[dest].x) > 1)
                return 16;
        }
        v.touch(4, -.38f * sign, -sign * 4, true);
        while (v.queued)
            v.frame();
        v.shell.sync();
        if (v.shell.current != original || v.visible)
            return 17;
        puts("four-finger scrub and cancel PASS");
        v.warm();
        v.slideOverride = 1;
        v.touch(4, .5f * sign, 0, false);
        v.frame();
        if (!v.fullSlide || v.queued || fabs(v.slide.p - .5f * sign) > .0001f)
            return 18;
        UINT a = 0, b = 0;
        v.gpu.swap->GetLastPresentCount(&a);
        Sleep(250);
        v.gpu.swap->GetLastPresentCount(&b);
        if (a != b)
            return 19;
        if (v.projected(.33f * sign, 0) != 0 || v.projected(.33f * sign, 3 * sign) != sign ||
            v.projected(.01f * sign, 4 * sign) != 0)
            return 20;
        v.touch(4, .26f * sign, -sign, false);
        v.frame();
        if (fabs(v.slide.p - .26f * sign) > .0001f)
            return 21;
        v.touch(4, 0, 0, true);
        while (v.queued)
            v.frame();
        v.shell.sync();
        if (v.visible || v.shell.current != original)
            return 22;
        puts("full slide half hold 250ms, velocity, reverse and cancel PASS");
    }
    v.gpu = {};
    DestroyWindow(v.w);
}
