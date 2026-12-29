// Run on a fresh, never-switched-to Win32 desktop. No synthetic input, hooks,
// Explorer actions, screenshots, configuration writes or existing app windows.
inline int handoffFixture() {
    wchar_t name[96]{};
    swprintf_s(name, L"TaskViewX.InputFixture.%lu.%llu", GetCurrentProcessId(), GetTickCount64());
    auto original = GetThreadDesktop(GetCurrentThreadId());
    auto desk = CreateDesktopW(name, nullptr, nullptr, 0, DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS |
                                DESKTOP_WRITEOBJECTS | DESKTOP_ENUMERATE | DESKTOP_SWITCHDESKTOP, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { if (desk) CloseDesktop(desk); return 71; }
    int result = [] {
        struct Fixture {
            HWND h;
            Fixture(DWORD style, HWND parent = nullptr) : h(CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC",
                L"TaskViewX isolated handoff", style, 0, 0, 160, 100, parent, nullptr, GetModuleHandle(nullptr), nullptr)) {}
            ~Fixture() { if (h) DestroyWindow(h); }
        };
        Fixture fixtureHost(WS_POPUP), target(WS_OVERLAPPEDWINDOW), sibling(WS_OVERLAPPEDWINDOW);
        if (!fixtureHost.h || !target.h || !sibling.h) return 72;
        ShowWindow(target.h, SW_SHOWNOACTIVATE);
        ShowWindow(sibling.h, SW_SHOWNOACTIVATE);
        auto pump = [] {
            MSG m{}; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        };
        if (!selectionPresented(target.h, target.h) || selectionPresented(target.h, sibling.h)) return 73;
        EnableWindow(target.h, FALSE);
        if (selectionPresented(target.h, target.h)) return 74;
        EnableWindow(target.h, TRUE);
        ShowWindow(target.h, SW_SHOWMINNOACTIVE);
        if (!IsIconic(target.h) || selectionPresented(target.h, target.h)) return 75;

        // Leaving a cancelled visual must not restore a still-iconic app.
        MinimizeMotion motion;
        motion.source = target.h; motion.owner = fixtureHost.h;
        motion.tid = GetWindowThreadProcessId(target.h, &motion.pid);
        motion.reset(); pump();
        if (!IsIconic(target.h) || motion.source) return 76;

        // Real Windows restoration, then a late timer from the old minimize
        // animation. The timer must retire without sending another minimize.
        ShowWindow(target.h, SW_RESTORE);
        motion.source = target.h; motion.owner = fixtureHost.h; motion.playing = true;
        motion.tid = GetWindowThreadProcessId(target.h, &motion.pid);
        motion.tick(); pump();
        if (IsIconic(target.h) || motion.source || motion.playing) return 77;

        // Enter the same close(true) path used by selecting a preview. This
        // desktop is not the user's input desktop; a denied focus transfer
        // must not be reported as a successful expand. Neither path may
        // dispatch a second activation/minimize on overlay teardown.
        ShowWindow(target.h, SW_SHOWMINNOACTIVE);
        Overview view;
        view.w = fixtureHost.h; view.visible = true; view.selected = 0; view.progress.p = 1; view.style.speed = 28;
        auto q = std::make_unique<Item>(); q->hwnd = target.h;
        q->ownerThread = GetWindowThreadProcessId(target.h, &q->ownerPid);
        view.shown.push_back(q.get()); view.items.push_back(std::move(q));
        view.close(true);
        if (view.dispatchedSelection != target.h ||
            (!selectionPresented(target.h, GetForegroundWindow()) && (view.activate || view.exitDuration))) return 78;
        view.hide(); pump();
        if (IsIconic(target.h) || view.dispatchedSelection || view.visible) return 79;

        // Interrupt an in-flight four-finger Show Desktop transition. New
        // contacts begin at the rendered displacement, not the old origin.
        VerticalMotion gate;
        view.visible = view.returning = true;
        view.restoreMode = view.dragging = false;
        view.handoff = 0; view.retreat = {.65f, 0.f, 1.f};
        view.verticalInput(.15f, 0.f, false, false, gate);
        if (!view.dragging || fabs(view.retreat.p - .50f) > .001f) return 81;
        view.verticalInput(.6f, 0.f, true, false, gate);
        if (view.dragging || view.retreat.target != 0.f) return 82;
        view.retreat = {.65f, 0.f, 1.f};
        view.verticalInput(.7f, 0.f, false, true, gate);
        if (view.retreat.target != 0.f || view.retreat.p != .65f) return 83;
        view.verticalInput(.7f, 0.f, true, true, gate);
        view.verticalInput(-.7f, 0.f, false, true, gate);
        if (view.retreat.target != 1.f) return 84;
        view.visible = view.returning = view.queued = false;
        return 0;
    }();
    if (!SetThreadDesktop(original)) return 80;
    CloseDesktop(desk);
    return result;
}

