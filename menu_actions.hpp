#pragma once
struct MenuTarget {
    HWND hwnd;
    DWORD pid, tid;
    bool valid() const {
        DWORD p{};
        return tid && GetWindowThreadProcessId(hwnd, &p) == tid && pid == p;
    }
};
int popup(POINT pt, const std::vector<MenuChoice> &list, LPCWSTR prompt = nullptr, bool confirm = false,
          wstring *input = nullptr) {
    if (menuActive.exchange(true))
        return 0;
    struct Reset {
        ~Reset() { menuActive = false; }
    } reset;
    auto &v = overview;
    v.keyboardOwnsSelection();
    int result = showFluent(host, pt, v.quickLight, list, prompt, confirm, input);
    if (result >= 0)
        return result;
    if (prompt)
        return MessageBox(host, prompt, L"TaskViewX", confirm ? MB_YESNO | MB_DEFBUTTON2 : MB_OK) == IDYES;
    auto create = [](auto &&self, const auto &choices) -> HMENU {
        auto menu = CreatePopupMenu();
        for (auto &c : choices) {
            UINT flags = (c.enabled ? 0 : MF_GRAYED) | (c.checked ? MF_CHECKED : 0);
            if (c.children.empty())
                AppendMenu(menu, flags, c.id, c.title.c_str());
            else
                AppendMenu(menu, flags | MF_POPUP, UINT_PTR(self(self, c.children)), c.title.c_str());
        }
        return menu;
    };
    HMENU menu = create(create, list);
    SetForegroundWindow(host);
    result = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, host, nullptr);
    DestroyMenu(menu);
    return result;
}
void removeDesktop(GUID target) {
    auto &s = overview.shell;
    if (popup({}, {}, L"删除此桌面并把窗口移至相邻桌面？", true) != 1 || FAILED(s.sync()))
        return;
    auto it = std::find(s.ids.begin(), s.ids.end(), target);
    if (it == s.ids.end() || s.ids.size() < 2)
        return;
    int index = int(it - s.ids.begin());
    report(s.m->Remove(s.spaces[index].get(), s.spaces[index ? index - 1 : 1].get()));
    s.sync();
    reload();
}
void context(int desk, int item, int count = 1) {
    auto &v = overview;
    auto &s = v.shell;
    POINT pt{};
    GetCursorPos(&pt);
    auto ids = s.ids;
    std::vector<MenuChoice> list;
    std::vector<MenuTarget> targets;
    bool group = count > 1;
    bool en = option(L"General", L"English", 0);
    auto t = [&](LPCWSTR zh, LPCWSTR eng) { return en ? eng : zh; };
    bool pinned = true;
    if (desk >= 0 && desk < int(ids.size())) {
        list = {{1, t(L"重命名", L"Rename")}, {2, t(L"选择桌面壁纸…", L"Choose background…")}};
        if (ids.size() > 1)
            list.push_back({3, t(L"删除桌面", L"Remove desktop")});
    } else if (item >= 0 && count > 0 && item + count <= int(v.shown.size())) {
        bool canPin = true;
        for (int j = item; j < item + count; ++j) {
            auto q = v.shown[j];
            targets.push_back({q->hwnd, q->ownerPid, q->ownerThread});
            BOOL state{};
            canPin &= SUCCEEDED(s.pinned(q->hwnd, &state));
            pinned &= !!state;
        }
        if (!group) {
            bool canSnap = (GetWindowLong(targets[0].hwnd, GWL_STYLE) & WS_THICKFRAME) != 0;
            list.push_back({9, t(L"左侧贴靠", L"Snap left"), {}, false, canSnap});
            list.push_back({10, t(L"右侧贴靠", L"Snap right"), {}, false, canSnap});
        }
        MenuChoice move{0, group ? t(L"将组移动至", L"Move group to") : t(L"移动到", L"Move to")};
        for (int i = 0; i < int(ids.size()); i++)
            if (i != s.current)
                move.children.push_back({100 + i, s.names[i]});
        move.children.push_back({99, t(L"新建桌面", L"New desktop")});
        move.enabled = !!s.m;
        list.push_back(move);
        list.push_back({4,
                        group ? t(L"在所有桌面上显示此组", L"Show group on all desktops")
                              : t(L"在所有桌面上显示此窗口", L"Show this window on all desktops"),
                        {},
                        canPin && pinned,
                        canPin});
        if (!group) {
            BOOL state{};
            bool can = SUCCEEDED(s.pinApp(targets.front().hwnd, &state));
            list.push_back({8,
                            t(L"在所有桌面上显示此应用的窗口", L"Show windows from this app on all desktops"),
                            {},
                            !!state,
                            can});
        }
        list.push_back({5, t(L"关闭", L"Close")});
    } else
        list = {{6, L"TaskViewX  设置"}, {7, t(L"恢复 Windows 并退出", L"Restore Windows and exit")}};
    int id = popup(pt, list);
    if (!id)
        return;
    if (id == 6) {
        v.close(false);
        settings();
        return;
    }
    if (id == 7) {
        PostMessage(host, STOP, 0, 0);
        return;
    }
    if (!v.visible || v.closing || v.switching || FAILED(s.sync()))
        return;
    for (auto &target : targets)
        if (!target.valid())
            return;
    if (id <= 3) {
        if (desk < 0 || desk >= int(ids.size()))
            return;
        auto guid = ids[desk];
        auto it = std::find(s.ids.begin(), s.ids.end(), guid);
        if (it == s.ids.end())
            return;
        desk = int(it - s.ids.begin());
        if (id == 3) {
            removeDesktop(guid);
            return;
        }
        wstring value = s.names[desk];
        if (id == 1) {
            if (!popup(pt, {}, t(L"重命名桌面", L"Rename desktop"), true, &value) || value.empty())
                return;
        } else {
            wchar_t path[MAX_PATH]{};
            OPENFILENAME of{sizeof of};
            of.hwndOwner = host;
            of.lpstrFile = path;
            of.nMaxFile = MAX_PATH;
            of.lpstrFilter = L"图片\0*.jpg;*.png;*.bmp;*.jpeg\0";
            of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
            if (!GetOpenFileName(&of))
                return;
            value = path;
        }
        if (SUCCEEDED(s.sync()) && desk < int(s.ids.size()) && s.ids[desk] == guid)
            report(s.set(desk, value, id == 2));
    } else if (!targets.empty()) {
        HWND h = targets.front().hwnd;
        if (id == 9 || id == 10) {
            if (IsIconic(h) || IsZoomed(h))
                ShowWindowAsync(h, SW_RESTORE);
            MONITORINFO mi{sizeof mi};
            if (!GetMonitorInfo(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi))
                return;
            auto box = mi.rcWork;
            LONG middle = (box.left + box.right) / 2;
            if (id == 9)
                box.right = middle;
            else
                box.left = middle;
            if (!SetWindowPos(h, nullptr, box.left, box.top, box.right - box.left, box.bottom - box.top,
                              SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS))
                report(E_FAIL);
            v.restoreSelection(h, item);
            v.close(true);
            return;
        }
        if (id == 5 && !group) {
            for (int j = 0; j < int(v.shown.size()); ++j)
                if (v.shown[j]->hwnd == h) {
                    v.dismissWindow(j);
                    break;
                }
            return;
        }
        if (id == 8)
            report(s.pinApp(h));
        int dest = -1;
        if (id >= 99) {
            GUID target{};
            if (id == 99) {
                com_ptr<Space> created;
                if (!s.m || FAILED(s.m->Create(created.put())) || !created || FAILED(created->Id(&target)) ||
                    FAILED(s.sync())) {
                    report(E_FAIL);
                    return;
                }
                v.newDesk = target;
                v.insertion = 0;
                v.last = Clock::now();
            } else if (id - 100 < int(ids.size()))
                target = ids[id - 100];
            auto it = std::find(s.ids.begin(), s.ids.end(), target);
            if (it == s.ids.end())
                return;
            dest = int(it - s.ids.begin());
        }
        bool failed = false;
        for (auto &target : targets) {
            if (!target.valid())
                continue;
            if (id == 5)
                failed |= !PostMessage(target.hwnd, WM_CLOSE, 0, 0);
            if (dest >= 0)
                failed |= FAILED(s.move(target.hwnd, dest));
            if (id == 4) {
                BOOL state{};
                if (FAILED(s.pinned(target.hwnd, &state)))
                    failed = true;
                else if (!!state == pinned)
                    failed |= FAILED(s.move(target.hwnd, -1));
            }
        }
        if (failed)
            report(E_FAIL);
    }
    s.sync();
    reload();
}
