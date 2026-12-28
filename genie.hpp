#pragma once
#include <windows.h>
namespace genie {
void warm();
bool prepare(HWND window, HWND overlay, RECT &box, POINT origin, bool open);
bool ready();
void remember();
unsigned lastStatus();
bool cached(HWND window, DWORD pid, DWORD tid);
bool draw(float progress, POINT target, float radius);
void clear(bool remember);
void destroyed(HWND window);
unsigned cachedWindows();
unsigned cacheBytes(bool largest);
void shutdown();
} // namespace genie
