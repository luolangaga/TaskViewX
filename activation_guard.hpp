#pragma once
#include <windows.h>

// A shell animation is not evidence that Windows accepted foreground activation.
// Validate the intended HWND, or its actual enabled modal, not a sibling or a
// same-process main window. No foreground permission tricks or input synthesis.
inline HWND selectionRecipient(HWND owner) {
    if (!owner || !IsWindowVisible(owner))
        return nullptr;
    if (IsWindowEnabled(owner))
        return owner;
    HWND modal = GetLastActivePopup(owner);
    DWORD a{}, b{};
    if (!modal || modal == owner || !GetWindowThreadProcessId(owner, &a) ||
        !GetWindowThreadProcessId(modal, &b) || a != b ||
        GetAncestor(owner, GA_ROOTOWNER) != GetAncestor(modal, GA_ROOTOWNER) ||
        !IsWindowVisible(modal) || !IsWindowEnabled(modal))
        return nullptr;
    return modal;
}
inline bool selectionPresented(HWND owner, HWND current) {
    auto target = selectionRecipient(owner);
    return target && target == current && !IsIconic(owner) && !IsIconic(target);
}
