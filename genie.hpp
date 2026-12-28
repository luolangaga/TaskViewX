#pragma once
#include <windows.h>
namespace genie {
void warm();
bool prepare(HWND window, HWND overlay, RECT &box, POINT origin, bool open);
bool ready();
bool draw(float progress, POINT target, float radius);
void clear(bool remember);
void expire();
void shutdown();
} // namespace genie
