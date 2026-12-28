#pragma once
#include <appmodel.h>
// Only the UI Automation worker touches Explorer. Input and paint read immutable snapshots.
struct DockTarget {
    HWND tray{}, window{};
    DWORD pid{}, tid{};
    RECT button{}, bar{};
    bool single{};
    bool valid() const {
        DWORD now{};
        RECT rect{};
        return GetWindowThreadProcessId(window, &now) == tid && now == pid && IsWindowVisible(window) &&
               GetWindowRect(tray, &rect) && EqualRect(&rect, &bar);
    }
    POINT center() const { return {(button.left + button.right) / 2, (button.top + button.bottom) / 2}; }
};
struct DockSnapshot {
    ULONGLONG stamp{};
    std::vector<DockTarget> targets;
};
inline std::atomic<std::shared_ptr<DockSnapshot>> dockSnapshot;
inline std::atomic<bool> animateMinimize{};
inline HANDLE dockWake{};
inline constexpr UINT dockRestore = WM_APP + 156;
// Explorer owns an open hover flyout. Consuming its click leaves the old
// thumbnail crop on screen while the source changes from iconic to restored.
inline bool dockFlyout(const DockTarget &button) {
    auto p = button.center();
    auto bar = button.bar;
    MONITORINFO mi{sizeof mi};
    if (!GetMonitorInfo(MonitorFromWindow(button.tray, MONITOR_DEFAULTTONEAREST), &mi))
        return true;
    auto m = mi.rcMonitor;
    int inset = MulDiv(42, GetDpiForWindow(button.tray), 96);
    if (bar.right - bar.left > bar.bottom - bar.top)
        p.y = p.y < (m.top + m.bottom) / 2 ? bar.bottom + inset : bar.top - inset;
    else
        p.x = p.x < (m.left + m.right) / 2 ? bar.right + inset : bar.left - inset;
    HWND flyout = GetAncestor(WindowFromPoint(p), GA_ROOT);
    wchar_t cls[96]{};
    if (!flyout || !GetClassName(flyout, cls, 96))
        return false;
    if (wcscmp(cls, L"XamlExplorerHostIslandWindow") && wcscmp(cls, L"TaskListThumbnailWnd"))
        return false;
    DWORD shell{}, pid{};
    GetWindowThreadProcessId(button.tray, &shell);
    GetWindowThreadProcessId(flyout, &pid);
    return shell && shell == pid;
}
inline bool dockLookup(HWND h, POINT pt, DockTarget &out) {
    auto list = dockSnapshot.load();
    if (!list || GetTickCount64() - list->stamp > 3400)
        return false;
    for (auto &t : list->targets) {
        if (h ? t.window != h : !t.single || !PtInRect(&t.button, pt) || !IsIconic(t.window))
            continue;
        if (h && MonitorFromWindow(t.tray, MONITOR_DEFAULTTONEAREST) !=
                     MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST))
            continue;
        if (!t.valid())
            continue;
        DWORD cloak{};
        if (!h && (FAILED(DwmGetWindowAttribute(t.window, DWMWA_CLOAKED, &cloak, sizeof cloak)) || cloak))
            continue;
        if (!h && (GetAncestor(WindowFromPoint(pt), GA_ROOT) != t.tray || dockFlyout(t)))
            continue;
        out = t;
        return true;
    }
    return false;
}
inline void readDock(IUIAutomation *u, HWND tray, DockSnapshot &snapshot, Collection *views) {
    using winrt::com_ptr;
    com_ptr<IUIAutomationElement> root;
    com_ptr<IUIAutomationCondition> cond;
    com_ptr<IUIAutomationElementArray> peers;
    VARIANT type{};
    type.vt = VT_BSTR;
    type.bstrVal = SysAllocString(L"Taskbar.TaskListButtonAutomationPeer");
    auto hr = u->CreatePropertyCondition(UIA_ClassNamePropertyId, type, cond.put());
    VariantClear(&type);
    RECT bar{};
    if (FAILED(hr) || !GetWindowRect(tray, &bar) || FAILED(u->ElementFromHandle(tray, root.put())) || !root ||
        FAILED(root->FindAll(TreeScope_Descendants, cond.get(), peers.put())) || !peers)
        return;
    struct Entry {
        wstring id;
        RECT r;
        bool single;
    };
    struct Context {
        std::vector<Entry> entries;
        HWND tray;
        RECT bar;
        DockSnapshot *snapshot;
    };
    Context data{{}, tray, bar, &snapshot};
    int n = 0;
    peers->get_Length(&n);
    for (int i = 0; i < n; i++) {
        com_ptr<IUIAutomationElement> el;
        RECT r{}, clip{};
        if (FAILED(peers->GetElement(i, el.put())) || !el || FAILED(el->get_CurrentBoundingRectangle(&r)) ||
            !IntersectRect(&clip, &bar, &r) || !EqualRect(&clip, &r))
            continue;
        BSTR id{}, label{};
        el->get_CurrentAutomationId(&id);
        el->get_CurrentName(&label);
        wstring key = id ? id : L"", name = label ? label : L"";
        SysFreeString(id);
        SysFreeString(label);
        if (!key.starts_with(L"Appid: "))
            continue;
        bool single = name.find(L" - 1 个运行窗口") != wstring::npos ||
                      name.find(L" - 1 running window") != wstring::npos;
        data.entries.push_back({key.substr(7), r, single});
    }
    // Multiple ungrouped buttons may expose the same application ID.
    const auto entries = data.entries;
    std::erase_if(data.entries, [&](const Entry &entry) {
        return std::count_if(entries.begin(), entries.end(), [&](const Entry &candidate) {
                   return !_wcsicmp(entry.id.c_str(), candidate.id.c_str());
               }) != 1;
    });
    if (data.entries.empty())
        return;
    // Shell groups can have a process-wide AppID that is absent from the HWND property store.
    if (views)
        for (auto &e : data.entries) {
            com_ptr<IObjectArray> group;
            UINT count{};
            if (FAILED(views->ByApp(e.id.c_str(), group.put())) || !group || FAILED(group->GetCount(&count)))
                continue;
            for (UINT i = 0; i < count; i++) {
                com_ptr<WindowView> view;
                HWND h{};
                DWORD pid{}, cloak{};
                if (FAILED(group->GetAt(i, IID_PPV_ARGS(view.put()))) || !view ||
                    FAILED(view->Thumbnail(&h)) || !h || !IsWindowVisible(h) ||
                    FAILED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof cloak)) || cloak)
                    continue;
                auto tid = GetWindowThreadProcessId(h, &pid);
                if (tid && pid != GetCurrentProcessId() && (GetWindowLong(h, GWL_STYLE) & WS_MINIMIZEBOX))
                    snapshot.targets.push_back({tray, h, pid, tid, e.r, bar, e.single});
            }
        }
    EnumWindows(
        [](HWND h, LPARAM value) -> BOOL {
            auto &c = *reinterpret_cast<Context *>(value);
            DWORD pid{};
            auto tid = GetWindowThreadProcessId(h, &pid);
            DWORD cloak{};
            LONG ex = GetWindowLong(h, GWL_EXSTYLE);
            if (!tid || pid == GetCurrentProcessId() || !IsWindowVisible(h) ||
                !(GetWindowLong(h, GWL_STYLE) & WS_MINIMIZEBOX) ||
                (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) ||
                (GetWindow(h, GW_OWNER) && !(ex & WS_EX_APPWINDOW)) ||
                FAILED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloak, sizeof cloak)) || cloak)
                return TRUE;
            for (auto &t : c.snapshot->targets)
                if (t.window == h && t.tray == c.tray)
                    return TRUE;
            wchar_t exe[1024]{}, app[512]{};
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (process) {
                DWORD len = 1024;
                if (!QueryFullProcessImageName(process, 0, exe, &len))
                    exe[0] = 0;
                UINT32 chars = 512;
                if (GetApplicationUserModelId(process, &chars, app) != ERROR_SUCCESS)
                    app[0] = 0;
                CloseHandle(process);
            }
            wstring explicitId;
            com_ptr<IPropertyStore> store;
            if (!IsHungAppWindow(h) && SUCCEEDED(SHGetPropertyStoreForWindow(h, IID_PPV_ARGS(store.put()))) &&
                store) {
                PROPVARIANT id{};
                if (SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &id)) && id.vt == VT_LPWSTR && id.pwszVal)
                    explicitId = id.pwszVal;
                PropVariantClear(&id);
            }
            for (auto key : {explicitId.c_str(), (LPCWSTR)app, (LPCWSTR)exe}) {
                if (!*key)
                    continue;
                for (auto &e : c.entries)
                    if (!_wcsicmp(e.id.c_str(), key)) {
                        c.snapshot->targets.push_back({c.tray, h, pid, tid, e.r, c.bar, e.single});
                        return TRUE;
                    }
            }
            return TRUE;
        },
        (LPARAM)&data);
    for (auto &t : snapshot.targets)
        if (t.tray == tray && t.single) {
            for (auto &other : snapshot.targets)
                if (t.tray == other.tray && t.window != other.window && EqualRect(&t.button, &other.button))
                    t.single = false;
        }
}
