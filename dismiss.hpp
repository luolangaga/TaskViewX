// Included in Overview. A close request belongs to the HWND that was clicked,
// never to a later occupant of the same grid slot.
struct Dismissal {
    HWND hwnd{};
    DWORD pid{}, thread{};
    float phase = 0;
    bool posted = false;
    ULONGLONG deadline = 0;
    bool valid() const {
        DWORD owner{};
        return hwnd && GetWindowThreadProcessId(hwnd, &owner) == thread && owner == pid &&
               IsWindowVisible(hwnd);
    }
    void post() {
        if (posted)
            return;
        posted = true;
        deadline = GetTickCount64() + 650;
        if (valid() && !PostMessage(hwnd, WM_CLOSE, 0, 0))
            deadline = 0;
    }
} dismiss;
bool blockAltRelease = false;
void dismissWindow(int index) {
    if (dismiss.hwnd || !visible || closing || switching || returning || quickActive || index < 0 ||
        index >= int(shown.size()))
        return;
    auto q = shown[index];
    dismiss.hwnd = q->hwnd;
    dismiss.thread = GetWindowThreadProcessId(q->hwnd, &dismiss.pid);
    if (!dismiss.valid() || q->ownerPid != dismiss.pid || q->ownerThread != dismiss.thread) {
        dismiss = {};
        return;
    }
    blockAltRelease = alt;
    keyboardOwnsSelection();
    if (index == selected && shown.size() > 1)
        selected = index + 1 < int(shown.size()) ? index + 1 : index - 1;
    last = Clock::now();
    queue();
}
void checkDismissal() {
    if (!dismiss.hwnd || !dismiss.posted)
        return;
    bool gone = !dismiss.valid();
    if (!gone && IsWindowEnabled(dismiss.hwnd) && GetTickCount64() < dismiss.deadline)
        return;
    KillTimer(w, 48);
    HWND old = dismiss.hwnd;
    dismiss = {};
    if (!gone) {
        // A save dialog or a veto must not be hidden by the topmost overview.
        if (!IsWindowEnabled(old) || GetLastActivePopup(old) != old) {
            activate = nullptr;
            hide();
            return;
        }
        queue();
        return;
    }
    auto keep = chosen();
    int fallback = selected;
    shown.clear();
    std::erase_if(items, [&](auto &q) { return q->hwnd == old; });
    std::erase_if(mini, [&](auto &m) { return m.q->hwnd == old; });
    layout(true);
    restoreSelection(keep, fallback);
    last = Clock::now();
    queue();
}
void animateDismissal(float dt) {
    if (!dismiss.hwnd || dismiss.posted)
        return;
    dismiss.phase = style.speed <= 0
                        ? 1.f
                        : std::min(1.f, dismiss.phase + std::min(.04f, dt) /
                                                            std::clamp(.18f * 28 / style.speed, .115f, .28f));
    if (dismiss.phase >= 1) {
        dismiss.post();
        SetTimer(w, 48, 22, nullptr);
    } else
        queue();
}
