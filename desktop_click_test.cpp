// Exercise the shipping window procedure with local window messages. No keyboard hook.
#include "main.cpp"
#include <psapi.h>
int main(int argc, char **argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    WNDCLASS wc{};
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpfnWndProc = proc;
    wc.lpszClassName = L"TaskViewX.ClickTest";
    RegisterClass(&wc);
    auto &v = overview;
    host = v.w =
        CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST, wc.lpszClassName,
                       L"TaskViewX QA", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    if (!host || FAILED(v.shell.connect()) || FAILED(v.shell.sync()) ||
        (argc == 1 && v.shell.spaces.size() < 2))
        return 1;
    if (argc == 2 && std::string(argv[1]) == "scroll") {
        v.warm();
        v.open(false, true);
        if (v.shown.size() < 5)
            return 80;
        v.progress = {1, 0, 1};
        v.style.grouped = false;
        v.style.material = 4;
        for (int layout : {0, 1, 2, 3, 4}) {
            v.style.layout = layout;
            v.layout(false);
            v.frame();
            v.wheel(100, 0, 0);
            v.scroll.p = v.scroll.target;
            v.frame();
            if (v.scroll.target != v.scrollMax)
                return 81;
            v.wheel(-100, 0, 0);
            v.scroll.p = v.scroll.target;
            v.frame();
            if (v.scroll.target != 0)
                return 82;
            printf("layout=%d extent=%.1f\n", layout, v.scrollMax);
        }
        v.hide();
        return 0;
    }
    if (argc == 2 && (std::string(argv[1]) == "menu" || std::string(argv[1]) == "dialog")) {
        v.warm();
        v.open(false, true);
        v.progress = {1, 0, 1};
        v.frame();
        RECT r{};
        GetWindowRect(host, &r);
        SetTimer(host, 990, 4500, [](HWND w, UINT, UINT_PTR id, DWORD) {
            KillTimer(w, id);
            PostQuitMessage(0);
        });
        int id = showFluent(host, {r.left + 380, r.top + 250}, false,
                            {{9, L"左侧贴靠"},
                             {10, L"右侧贴靠"},
                             {0, L"移动到", {{100, L"桌面 2"}, {99, L"新建桌面"}}},
                             {4, L"在所有桌面上显示此窗口"},
                             {8, L"在所有桌面上显示此应用的窗口"},
                             {5, L"关闭"}},
                            std::string(argv[1]) == "dialog" ? L"删除此桌面？" : nullptr, true);
        printf("menu id=%d\n", id);
        v.hide();
        return id < 0 ? 1 : 0;
    }
    if (argc == 2 && std::string(argv[1]) == "overflow") {
        auto &s = v.shell;
        auto baseline = s.ids;
        GUID origin = s.ids[s.current];
        std::vector<GUID> created;
        bool ok = true;
        for (int i = int(baseline.size()); i < 10; ++i) {
            com_ptr<Space> added;
            GUID id{};
            if (FAILED(s.m->Create(added.put())) || !added || FAILED(added->Id(&id)) || id == GUID_NULL ||
                std::find(baseline.begin(), baseline.end(), id) != baseline.end()) {
                ok = false;
                break;
            }
            created.push_back(id);
        }
        auto settle = [&]() {
            int frameCount = 0;
            auto deadline = GetTickCount64() + 4500;
            while ((v.queued || v.verifying) && GetTickCount64() < deadline) {
                if (v.queued) {
                    SendMessage(host, FRAME, 0, 0);
                    frameCount++;
                }
                if (v.verifying)
                    SendMessage(host, WM_TIMER, 46, 0);
                Sleep(5);
            }
            return v.queued || v.verifying ? -1 : frameCount;
        };
        auto openStrip = [&]() {
            syncOverlay();
            v.warm();
            v.open(false, true);
            v.style.desktop = 1;
            v.style.speed = 28;
            v.progress = {1, 0, 1};
            v.frame();
            settle();
        };
        if (FAILED(s.sync()) || s.ids.size() < 10)
            ok = false;
        auto ids = s.ids;
        for (int dest : {8, 9, 8, 9}) {
            if (!ok)
                break;
            openStrip();
            auto bar = v.strip.bounds;
            v.wheel(-20, bar.x + 50, bar.y + 20);
            settle();
            float width = v.tabs[0].w;
            v.wheel(20, bar.x + 50, bar.y + 20);
            int scrollFrames = settle();
            auto b = v.tabs.at(dest);
            if (std::abs(width - 180 * v.k) > 1 || std::abs(b.w - width) > 1 ||
                v.tabIds.at(dest) != ids[dest]) {
                ok = false;
                break;
            }
            auto xy = MAKELPARAM(int(b.x + b.w * .5f), int(b.y + b.h * .5f));
            SendMessage(host, WM_LBUTTONDOWN, MK_LBUTTON, xy);
            SendMessage(host, WM_LBUTTONUP, 0, xy);
            bool accepted = v.exitDesktop == ids[dest];
            int frameCount = settle();
            Sleep(200);
            ok = accepted && frameCount > 0 && SUCCEEDED(s.sync()) && s.ids[s.current] == ids[dest] &&
                 !v.visible;
            printf("desktop %d actual=%d width=%.1f DIP scroll=%d frameCount=%d ok=%d\n", dest + 1,
                   s.current + 1, width / v.k, scrollFrames, frameCount, ok);
        }
        if (v.visible) {
            v.desktopGoal = -1;
            v.exitDesktop = {};
            v.hide();
        }
        v.requestDesktop(origin);
        settle();
        if (FAILED(s.sync()) || s.ids[s.current] != origin)
            ok = false;
        if (ok && !created.empty()) {
            openStrip();
            v.strip.reveal(int(s.ids.size()) - 1, int(s.ids.size()));
            v.queue();
            settle();
            auto last = created.back();
            v.startRemoval(last);
            int frameCount = settle();
            bool removed = SUCCEEDED(s.sync()) && std::find(s.ids.begin(), s.ids.end(), last) == s.ids.end();
            printf("delete frameCount=%d removed=%d\n", frameCount, removed);
            ok &= removed && frameCount > 2;
            v.hide();
        }
        for (auto i = created.rbegin(); i != created.rend(); ++i) {
            if (FAILED(s.sync())) {
                ok = false;
                break;
            }
            auto from = std::find(s.ids.begin(), s.ids.end(), *i),
                 to = std::find(s.ids.begin(), s.ids.end(), origin);
            if (from != s.ids.end() && to != s.ids.end())
                ok &= SUCCEEDED(
                    s.m->Remove(s.spaces[from - s.ids.begin()].get(), s.spaces[to - s.ids.begin()].get()));
        }
        bool restored = SUCCEEDED(s.sync()) && s.ids == baseline && s.ids[s.current] == origin;
        printf("created=%zu restored=%d\n", created.size(), restored);
        return ok && restored ? 0 : 139;
    }
    if (argc == 2 && std::string(argv[1]) == "insert") {
        v.warm();
        v.open(false, true);
        v.style.desktop = 1;
        v.progress = {1, 0, 1};
        v.frame();
        auto before = v.shell.ids;
        auto original = v.shell.spaces[v.shell.current];
        if (v.tabs.size() != before.size() + 1)
            return 124;
        auto b = v.tabs.back();
        auto xy = MAKELPARAM(int(b.x + b.w * .5f), int(b.y + b.h * .5f));
        SendMessage(host, WM_LBUTTONDOWN, MK_LBUTTON, xy);
        SendMessage(host, WM_LBUTTONUP, 0, xy);
        int count = 0;
        while (v.queued && count < 110) {
            Sleep(4);
            v.frame();
            ++count;
        }
        auto it = std::find(v.shell.ids.begin(), v.shell.ids.end(), v.newDesk);
        if (it == v.shell.ids.end() || std::find(before.begin(), before.end(), v.newDesk) != before.end())
            return 125;
        auto added = v.shell.spaces[it - v.shell.ids.begin()];
        bool complete = v.insertion == 1 && v.tabs.size() == before.size() + 2;
        v.hide();
        auto hr = v.shell.m->Remove(added.get(), original.get());
        v.shell.sync();
        printf("insertFrames=%d settled=%d removed=%08lx originalList=%d\n", count, complete, hr,
               v.shell.ids == before);
        return complete && count > 2 && v.shell.ids == before ? 0 : 126;
    }
    if (argc == 2 && std::string(argv[1]) == "groups") {
        for (bool alt : {false, true}) {
            v.warm();
            v.open(alt, true);
            v.style.grouped = true;
            v.layout(false);
            v.progress = {1, 0, 1};
            v.frame();
            if (v.groups.empty()) {
                auto mon = MonitorFromWindow(host, MONITOR_DEFAULTTOPRIMARY);
                std::vector<Overview::Tile> pair{{mon, {0, 0, .5f, 1}}, {mon, {.5f, 0, .5f, 1}}};
                if (!v.completeTiles(pair))
                    return 132;
                pair.pop_back();
                if (v.completeTiles(pair) || v.shown.size() != v.items.size())
                    return 133;
                printf(
                    "alt=%d no complete live set, individual windows=%zu; synthetic pair and single PASS\n",
                    alt, v.shown.size());
                v.hide();
                continue;
            }
            int count = 0;
            for (auto &g : v.groups)
                if (g.count > 1) {
                    printf("snap=%d ", g.count);
                    if (g.count == 2 && g.tiles[0].rect.h > .98f && g.tiles[1].rect.h > .98f) {
                        auto a = v.shown[g.first]->to, b = v.shown[g.first + 1]->to;
                        if (a.x > b.x)
                            std::swap(a, b);
                        float gap = (b.x - a.x - a.w) / v.k;
                        printf("gapDip=%.2f ", gap);
                        if (gap < 4 || gap > 10)
                            return 131;
                    }
                    if (!v.completeTiles(g.tiles))
                        return 129;
                    auto bad = g.tiles;
                    bad.push_back(g.tiles.front());
                    if (v.completeTiles(bad))
                        return 130;
                }
            for (auto &g : v.groups)
                for (int i = 0; i < g.count; ++i) {
                    auto q = v.shown[g.first + i];
                    auto b = q->to;
                    if (b.w <= 0 || b.h <= 0 || !g.bounds.has(b.x + b.w * .5f, b.y + b.h * .5f))
                        return 127;
                    ++count;
                }
            printf("alt=%d groups=%zu windows=%d\n", alt, v.groups.size(), count);
            if (!count || count != int(v.items.size()))
                return 128;
            v.hide();
        }
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "memory") {
        auto sample = [&](const char *stage) {
            auto until = GetTickCount64() + 400;
            while (GetTickCount64() < until) {
                MSG m{};
                while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&m);
                    DispatchMessage(&m);
                }
                Sleep(4);
            }
            PROCESS_MEMORY_COUNTERS_EX info{};
            GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&info),
                                 sizeof info);
            printf("%s private=%.1f ws=%.1f\n", stage, info.PrivateUsage / 1048576.,
                   info.WorkingSetSize / 1048576.);
        };
        sample("base");
        v.warm();
        sample("warm");
        for (int i = 0; i < 3; i++) {
            v.open(false, true);
            v.progress = {1, 0, 1};
            v.frame();
            sample("open");
            v.hide();
            sample("hide");
        }
        KillTimer(host, 44);
        v.releasePreviews();
        sample("reduced");
        v.trimIdle();
        sample("deep");
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "idle") {
        v.warm();
        for (int i = 0; i < 3; i++) {
            if (i == 0)
                v.releasePreviews();
            else
                v.trimIdle();
            if (i == 0 ? !v.gpu.reduced : !v.gpu.sleeping)
                return 115;
            auto start = Clock::now();
            v.quick(0, false);
            v.quickIcons = true;
            v.frame();
            if (v.gpu.sleeping || v.iconSlots.size() != v.shown.size())
                return 116;
            for (int j = 0; j < int(v.iconSlots.size()); ++j) {
                auto b = v.iconSlots[j];
                if (v.iconAt(b.x + b.w / 2, b.y + b.h / 2) != j)
                    return 117;
            }
            printf("wake=%d icons=%zu ms=%.1f\n", i, v.iconSlots.size(),
                   std::chrono::duration<double, std::milli>(Clock::now() - start).count());
            v.hide();
        }
        v.bindDesktop();
        printf("shell desktop=%d\n", !!v.desktopSurface);
        return v.desktopSurface ? 0 : 118;
    }
    if (argc == 2 && std::string(argv[1]) == "recovery") {
        std::thread input(padThread);
        while (!padReady)
            Sleep(1);
        bool ok = rawWindow && padSink(rawWindow);
        receivePad = true;
        RAWINPUTDEVICE drop{13, 5, RIDEV_REMOVE, nullptr};
        for (int i = 0; i < 3 && ok; i++) {
            auto start = GetTickCount64();
            ok = !!RegisterRawInputDevices(&drop, 1, sizeof drop);
            while (!registeredPad(rawWindow) && GetTickCount64() - start < 1000)
                Sleep(5);
            ok = ok && registeredPad(rawWindow);
            printf("watchdog recovered=%d ms=%llu\n", ok, GetTickCount64() - start);
        }
        receivePad = false;
        PostThreadMessage(GetThreadId(input.native_handle()), WM_QUIT, 0, 0);
        input.join();
        if (!ok)
            return 112;
        touching = true;
        v.warm();
        auto now = GetTickCount64();
        contactQueue = {{3, .5f, .8f, 7, now}, {3, .5f, .5f, 7, now + 10}};
        SendMessage(host, touchBatch, 0, 0);
        v.frame();
        if (!v.visible || !v.dragging)
            return 113;
        contactQueue = {{3, .5f, .5f, 14, now + 400}, {3, .72f, .5f, 14, now + 412}};
        SendMessage(host, touchBatch, 0, 0);
        ok = v.quickActive && v.dragging && gesture.axis == 3 && resets == 1;
        printf("missing lift to new horizontal=%d\n", ok);
        resetPadInteraction();
        return ok ? 0 : 114;
    }
    if (argc == 2 && std::string(argv[1]) == "dismiss") {
        for (int mode = 0; mode < 3; ++mode) {
            auto target =
                CreateWindowEx(WS_EX_APPWINDOW, L"STATIC", L"TaskViewX.CloseFixture", WS_OVERLAPPEDWINDOW, 30,
                               30, 720, 480, nullptr, nullptr, wc.hInstance, nullptr);
            if (!target)
                return 101;
            ShowWindow(target, SW_SHOWNOACTIVATE);
            v.warm();
            v.open(mode == 2, true);
            auto q = std::make_unique<Item>();
            q->hwnd = target;
            q->ownerThread = GetWindowThreadProcessId(target, &q->ownerPid);
            q->raise(host);
            q->name = L"Close fixture";
            q->from = {30, 30, 720, 480};
            q->ratio = 1.5f;
            v.items.insert(v.items.begin(), std::move(q));
            v.style.titles = v.style.caption = v.style.closeButton = 1;
            v.style.speed = 28;
            v.layout(false);
            v.selected = 0;
            v.opening = false;
            v.progress = {1, 0, 1};
            v.frame();
            if (v.chosen() != target)
                return 102;
            auto original = v.shown[0]->content.w;
            if (mode == 0) {
                auto b = v.shown[0]->closeHit;
                if (!b.w)
                    return 103;
                auto xy = MAKELPARAM(int(b.x + b.w / 2), int(b.y + b.h / 2));
                for (auto p : v.shown)
                    if (p->hwnd != target && p->hit.has(b.x + b.w / 2, b.y + b.h / 2))
                        return 104;
                SendMessage(host, WM_LBUTTONDOWN, MK_LBUTTON, xy);
                SendMessage(host, WM_LBUTTONUP, 0, xy);
            } else
                SendMessage(host, SEARCH, VK_DELETE, 0);
            if (v.dismiss.hwnd != target)
                return 105;
            int shrinkFrames = 0;
            bool shrank = false;
            while (v.queued && !v.dismiss.posted && shrinkFrames++ < 120) {
                Sleep(4);
                v.frame();
                if (!v.dismiss.posted && v.shown[0]->content.w < original * .94f && IsWindow(target))
                    shrank = true;
            }
            MSG m{};
            if (!shrank || !PeekMessage(&m, target, WM_CLOSE, WM_CLOSE, PM_REMOVE) ||
                PeekMessage(&m, target, WM_CLOSE, WM_CLOSE, PM_NOREMOVE))
                return 106;
            if (mode != 1)
                SendMessage(target, WM_CLOSE, 0, 0);
            v.dismiss.deadline = 0;
            v.checkDismissal();
            if (mode == 2) {
                SendMessage(host, ACCEPT, 1, 0);
                if (v.activate)
                    return 107;
            }
            for (int i = 0; i < 150 && v.queued; i++) {
                Sleep(3);
                v.frame();
            }
            bool retained =
                std::any_of(v.items.begin(), v.items.end(), [&](auto &i) { return i->hwnd == target; });
            if (retained != (mode == 1) || v.dismiss.hwnd)
                return 108;
            printf("mode=%d animationFrames=%d shrink=%d retained=%d PASS\n", mode, shrinkFrames, shrank,
                   retained);
            if (mode == 1)
                DestroyWindow(target);
            v.hide();
        }
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "timing") {
        v.warm();
        for (int i = 0; i < 5; i++) {
            auto start = Clock::now();
            v.warm();
            auto warmed = Clock::now();
            v.prepared = false;
            v.quick(0, false);
            auto openedAt = Clock::now();
            printf("windows=%zu warm_ms=%.2f quick_prepare_ms=%.2f\n", v.items.size(),
                   std::chrono::duration<double, std::milli>(warmed - start).count(),
                   std::chrono::duration<double, std::milli>(openedAt - warmed).count());
            v.hide();
            auto repeat = Clock::now();
            v.quick(0, false);
            printf("rapid_prepare_ms=%.2f\n",
                   std::chrono::duration<double, std::milli>(Clock::now() - repeat).count());
            v.hide();
        }
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "selection") {
        for (bool alt : {false, true}) {
            v.warm();
            SendMessage(host, alt ? ALT : WIN, 1, 0);
            if (v.shown.size() < 3)
                return 90;
            v.opening = false;
            v.progress = {1, 0, 1};
            v.frame();
            int start = v.selected;
            auto before = v.selection;
            if (!v.focus.motion || v.outlined != v.chosen() || before.w <= 0)
                return 140;
            SendMessage(host, alt ? ALT : NEXT, 1, 0);
            int next = (start + 1) % int(v.shown.size());
            if (v.selected != next)
                return 91;
            auto expected = v.chosen();
            v.frame();
            auto mid = v.selection;
            for (int i = 0; i < 60 && v.queued; ++i)
                SendMessage(host, FRAME, 0, 0);
            auto end = v.selection;
            auto hit = v.shown[next]->hit;
            if (v.outlined != expected || !end.has(hit.x + hit.w / 2, hit.y + hit.h / 2) ||
                (v.style.speed && mid.x == end.x && mid.y == end.y))
                return 141;
            auto box = v.shown[start]->hit;
            auto xy = MAKELPARAM(int(box.x + box.w / 2), int(box.y + box.h / 2));
            SendMessage(host, WM_MOUSEMOVE, 0, xy);
            if (v.chosen() != expected || v.pointerMoved(v.selectionPointer))
                return 92;
            if (!v.pointerMoved({v.selectionPointer.x + LONG(10 * v.k), v.selectionPointer.y}))
                return 93;
            std::rotate(v.items.begin(), v.items.begin() + 1, v.items.end());
            v.layout(true);
            if (v.chosen() != expected)
                return 94;
            reload();
            if (v.chosen() != expected)
                return 95;
            SendMessage(host, NEXT, WPARAM(-1), 0);
            SendMessage(host, NEXT, 1, 0);
            if (v.chosen() != expected)
                return 96;
            SendMessage(host, ACCEPT, alt ? 1 : 0, 0);
            if (v.activate != expected || !v.closing || opened)
                return 97;
            v.activate = nullptr;
            v.hide();
            printf("%s tab, stationary pointer, mouse handoff, reorder, reload, confirm PASS\n",
                   alt ? "Alt" : "Win");
        }
        SendMessage(host, WIN, 0, 0);
        v.shown[0]->to = {0, 0, 100, 80};
        v.shown[1]->to = {140, 0, 100, 80};
        v.shown[2]->to = {0, 120, 100, 80};
        v.shown.resize(3);
        v.selected = 0;
        for (auto [key, index] : {std::pair{VK_DOWN, 2}, {VK_UP, 0}, {VK_RIGHT, 1}, {VK_LEFT, 0}}) {
            SendMessage(host, NEXT, 1, key);
            if (v.selected != index)
                return 98;
        }
        SendMessage(host, CANCEL, 0, 0);
        if (v.activate || opened)
            return 99;
        v.hide();
        puts("directional navigation and cancel PASS");
        return 0;
    }
    if (argc > 1) {
        bool success = true;
        if (argc <= 3 && std::string(argv[1]) == "focus") {
            auto stop = CreateEvent(nullptr, TRUE, TRUE, nullptr);
            std::thread identify(watchButtons, stop);
            identify.join();
            CloseHandle(stop);
            auto list = buttons.load();
            if (!list || list->empty())
                return 11;
            auto r = list->front().bounds;
            MSLLHOOKSTRUCT click{};
            click.pt = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
            enabled = true;
            auto down = mouseHook(HC_ACTION, WM_LBUTTONDOWN, (LPARAM)&click);
            auto up = mouseHook(HC_ACTION, WM_LBUTTONUP, (LPARAM)&click);
            MSG event;
            bool routed = PeekMessage(&event, host, WIN, WIN, PM_REMOVE) != 0;
            printf("TaskViewButton x=%ld y=%ld consumed=%zd/%zd routed=%d\n", click.pt.x, click.pt.y, down,
                   up, routed);
            enabled = false;
            success = routed && down == 1 && up == 1;
        }
        HWND target = FindWindow(L"STATIC", L"TaskViewX.FocusFixture");
        if (!target)
            return 12;

        for (bool iconic : {argc > 2}) {
            if (iconic)
                ShowWindowAsync(target, SW_SHOWMINNOACTIVE);
            Sleep(180);
            v.warm();
            if (argc == 5) {
                v.open(false, true);
                v.progress = {1, 0, 1};
                v.frame();
                opened = true;
                HWND bar = FindWindow(L"Shell_TrayWnd", nullptr);
                RECT taskRect{};
                GetWindowRect(bar, &taskRect);
                MSLLHOOKSTRUCT m{};
                m.pt = {taskRect.left + (taskRect.right - taskRect.left) / 3,
                        (taskRect.top + taskRect.bottom) / 2};
                enabled = true;
                auto blocked = mouseHook(HC_ACTION, WM_LBUTTONDOWN, (LPARAM)&m);
                enabled = false;
                MSG e{};
                if (!PeekMessage(&e, host, taskbarExit, taskbarExit, PM_REMOVE))
                    return 61;
                DispatchMessage(&e);
                ShowWindowAsync(target, SW_RESTORE);
                Sleep(60);
                SetForegroundWindow(target);
                int count = 0;
                while (v.queued && count < 150) {
                    v.frame();
                    Sleep(4);
                    count++;
                }
                printf("taskbar blocked=%lld exitFrames=%d hidden=%d foreground=%d\n", (long long)blocked,
                       count, !v.visible, GetForegroundWindow() == target);
                bool ok = !blocked && !v.visible && !v.pending && GetForegroundWindow() == target;
                PostMessage(target, WM_CLOSE, 0, 0);
                return ok ? 0 : 62;
            }
            if (argc > 3) {
                v.quick(0, false);
                v.quickStay = false;
                int dest = -1;
                for (int i = 0; i < int(v.shown.size()); i++)
                    if (v.shown[i]->hwnd == target)
                        dest = i;
                if (dest < 0 || dest == v.quickOrigin)
                    return 54;
                float delta = (dest - v.quickOrigin) / v.quickScale;
                v.quick(delta, false);
                if (v.selected != dest)
                    return 55;
                while (v.queued)
                    v.frame();
                printf("heldSelection=%d ", v.shown[v.selected]->hwnd == target);
                v.quick(delta, true);
                int expansion = 0;
                while (v.launching && ++expansion < 100) {
                    Sleep(4);
                    v.frame();
                }
                printf("expand=%d ", expansion);
                v.repeatTouch();
                for (int j = 0; j < 7 && v.pending; j++) {
                    Sleep(45);
                    v.retryFocus();
                }
                Sleep(100);
                bool ok = !v.visible && GetForegroundWindow() == target && !IsIconic(target) && !v.holdDir;
                wchar_t cls[120]{};
                GetClassName(GetForegroundWindow(), cls, 120);
                LASTINPUTINFO info{sizeof info};
                GetLastInputInfo(&info);
                printf("valid=%d iconic=%d attempts=%d pending=%d class=%ls inputChanged=%d ",
                       IsWindow(target), IsIconic(target), v.attempts, !!v.pending, cls,
                       info.dwTime != v.focusTime);
                printf("releasedForeground=%d repeatStopped=%d\n", ok, !v.holdDir);
                PostMessage(target, WM_CLOSE, 0, 0);
                return ok ? 0 : 55;
            }
            v.open(false, true);
            v.progress = {1, 0, 1};
            v.frame();
            printf("hostForeground=%d iconicBefore=%d ", SetForegroundWindow(host), IsIconic(target));
            bool found = false;
            for (auto item : v.shown)
                if (item->hwnd == target) {
                    auto box = item->hit;
                    auto xy = MAKELPARAM(int(box.x + box.w * .5f), int(box.y + box.h * .5f));
                    if (std::string(argv[1]) == "click") {
                        DwmFlush();
                        POINT original{};
                        GetCursorPos(&original);
                        POINT point{GET_X_LPARAM(xy), GET_Y_LPARAM(xy)};
                        ClientToScreen(host, &point);
                        if (WindowFromPoint(point) != host || GetAsyncKeyState(VK_LBUTTON) < 0)
                            return 120;
                        SetCursorPos(point.x, point.y);
                        POINT actual{};
                        GetCursorPos(&actual);
                        if (actual.x != point.x || actual.y != point.y || WindowFromPoint(actual) != host)
                            return 121;
                        INPUT events[2]{};
                        events[0].type = events[1].type = INPUT_MOUSE;
                        events[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                        events[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
                        SendInput(2, events, sizeof(INPUT));
                        for (int i = 0; i < 50 && !v.closing; i++) {
                            MSG m{};
                            while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE))
                                DispatchMessage(&m);
                            Sleep(3);
                        }
                        GetCursorPos(&actual);
                        if (actual.x == point.x && actual.y == point.y)
                            SetCursorPos(original.x, original.y);
                        printf("mouseActivated=%d ", GetForegroundWindow() == host);
                    } else {
                        SendMessage(host, WM_LBUTTONDOWN, MK_LBUTTON, xy);
                        SendMessage(host, WM_LBUTTONUP, 0, xy);
                    }
                    printf("selectedTarget=%d ", v.activate == target);
                    if (v.activate != target)
                        return 122;
                    found = true;
                    break;
                }
            if (!found)
                return 13;
            while (v.queued)
                v.frame();
            for (int i = 0; i < 7 && v.pending; i++) {
                Sleep(45);
                v.retryFocus();
            }
            printf("shell=%08lx ", v.lastActivation);
            bool initialFocus = GetForegroundWindow() == target;
            Sleep(100);
            wchar_t cls[128]{};
            GetClassName(GetForegroundWindow(), cls, 128);
            LASTINPUTINFO input{sizeof input};
            GetLastInputInfo(&input);
            printf("initial=%d class=%ls changedInput=%d valid=%d ", initialFocus, cls,
                   input.dwTime != v.focusTime, IsWindow(target));
            printf("iconicAfter=%d attempts=%d pending=%d ", IsIconic(target), v.attempts, !!v.pending);
            bool ok = GetForegroundWindow() == target && !IsIconic(target);
            printf("minimized=%d foreground=%d\n", iconic, ok);
            success &= ok;
        }
        PostMessage(target, WM_CLOSE, 0, 0);
        return success ? 0 : 14;
    }
    int start = v.shell.current, other = start ? 0 : 1;
    if (argc == 1) {
        auto stop = CreateEvent(nullptr, TRUE, TRUE, nullptr);
        std::thread identify(watchButtons, stop);
        identify.join();
        CloseHandle(stop);
        buttonOwner = host;
        taskButtons.refresh();
        if (!taskButtons.surfaces.empty()) {
            auto surface = taskButtons.surfaces.front();
            auto r = buttons.load()->front().bounds;
            POINT point{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
            DwmFlush();
            bool intercept = WindowFromPoint(point) == surface;
            SendMessage(surface, WM_MOUSEMOVE, 0, MAKELPARAM(10, 10));
            SendMessage(surface, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(10, 10));
            SendMessage(surface, WM_LBUTTONUP, 0, MAKELPARAM(10, 10));
            MSG event;
            bool routed = PeekMessage(&event, host, WIN, WIN, PM_REMOVE) != 0;
            printf("button surface hit=%d routed=%d\n", intercept, routed);
            taskButtons.close();
            if (!intercept || !routed)
                return 52;
        } else
            printf("button probe unavailable\n");
        rawWindow = CreateWindow(L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
        touching = rawWindow && padSink(rawWindow);
        if (!touching)
            return 64;
        auto scrub = [&](int dest) {
            v.requestDesktop(v.shell.ids[dest]);
            while (v.verifying) {
                Sleep(85);
                v.checkDesktop();
            }
            v.shell.sync();
            // Simulate loss of this test process's sink after desktop handoff.
            RAWINPUTDEVICE drop{13, 5, RIDEV_REMOVE, nullptr};
            bool removed = RegisterRawInputDevices(&drop, 1, sizeof drop) != FALSE;
            syncOverlay();
            RAWINPUTDEVICE dev[64]{};
            UINT count = 64;
            bool recovered = false;
            if (GetRegisteredRawInputDevices(dev, &count, sizeof drop) != UINT(-1))
                for (UINT j = 0; j < count; j++)
                    if (dev[j].usUsagePage == 13 && dev[j].usUsage == 5 && dev[j].hwndTarget == rawWindow &&
                        (dev[j].dwFlags & RIDEV_INPUTSINK))
                        recovered = true;
            printf("removed=%d recovered=%d ", removed, recovered);
            v.warm();
            contactQueue = {{3, .5f, .8f, 7, 280}, {3, .5f, .25f, 7, 302}};
            SendMessage(host, touchBatch, 0, 0);
            gesture = {};
            v.frame();
            DWORD cloak = 0;
            DwmGetWindowAttribute(host, DWMWA_CLOAKED, &cloak, sizeof cloak);
            printf("next gesture visible=%d cloak=%lu ", IsWindowVisible(host), cloak);
            bool shown = IsWindowVisible(host) && !cloak && removed && recovered;
            v.hide();
            if (!shown)
                return false;
            printf("scrub dest=%d actual=%d hr=%08lx expired=%d\n", dest, v.shell.current, v.lastSwitch,
                   v.verifyExpired);
            Sleep(430);
            return v.shell.current == dest && !v.verifyExpired;
        };
        bool switched = scrub(other);
        bool restored = scrub(start);
        if (!switched || !restored)
            return 53;
    }
    GUID initial = v.shell.ids[start];
    auto test = [&](bool bottom, int dest) {
        v.warm();
        SendMessage(host, WIN, 0, 0);
        int enterFrames = 0;
        while (v.queued && enterFrames < 200) {
            v.frame();
            ++enterFrames;
            MSG m;
            while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE))
                DispatchMessage(&m);
        }
        printf("enterFrames=%d settled=%d ", enterFrames, v.progress.p == 1.f);
        v.style.bar = bottom;
        v.style.cards = bottom;
        v.style.desktop = bottom ? 1 : 0;
        v.layout(false);
        v.progress = {1, 0, 1};
        v.frame();
        DwmFlush();
        GUID expected = v.tabIds.at(dest);
        auto r = v.tabs.at(dest);
        LPARAM xy = MAKELPARAM(int(r.x + r.w * .5f), int(r.y + r.h * .5f));
        POINT pt{GET_X_LPARAM(xy), GET_Y_LPARAM(xy)};
        ClientToScreen(host, &pt);
        auto hit = WindowFromPoint(pt);
        wchar_t name[120]{};
        GetClassName(hit, name, 120);
        printf("hitHost=%d class=%ls rootLayer=%d pt=%ld,%ld ", hit == host, name,
               GetAncestor(hit, GA_ROOT) == v.focus.window, pt.x, pt.y);
        SendMessage(host, WM_LBUTTONDOWN, MK_LBUTTON, xy);
        SendMessage(host, WM_LBUTTONUP, 0, xy);
        if (!bottom)
            v.shell.m = nullptr; // force first Go to fail; verify reconnect by GUID
        while (v.queued) {
            v.frame();
            Sleep(4);
        }
        while (v.verifying) {
            Sleep(85);
            v.checkDesktop();
        }
        printf("rechecked=%d ", v.retried);
        Sleep(360);
        v.shell.sync();
        printf("%s click=%d expected=%08lx actual=%d id=%08lx hr=%08lx\n", bottom ? "bottom" : "top",
               dest + 1, expected.Data1, v.shell.current + 1, v.shell.ids.at(v.shell.current).Data1,
               v.lastSwitch);
        return hit == host && v.shell.current == dest && v.shell.ids.at(dest) == expected;
    };
    bool ok = test(false, other) && test(true, start);
    if (v.shell.current != start)
        v.shell.selectDesktop(initial);
    v.warm();
    v.open(false, true);
    v.touch(1, .88f, 0, false);
    v.frame();
    v.touch(1, 0, 0, false);
    v.frame();
    bool clear = !IsWindowVisible(host) && v.previousMaterial == 0;
    v.touch(1, .4f, 0, false);
    v.frame();
    bool reversed = IsWindowVisible(host) && v.progress.p == .4f;
    v.touch(1, 0, 0, true);
    while (v.queued)
        v.frame();
    printf("zero_hidden=%d reverse=%d settled_hidden=%d\n", clear, reversed, !IsWindowVisible(host));
    v.gpu = {};
    DestroyWindow(host);
    return ok && clear && reversed ? 0 : 2;
}
