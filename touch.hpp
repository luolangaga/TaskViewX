#pragma once
#include "shell.hpp"
#include <hidsdi.h>
#include <algorithm>
#include <cmath>
struct Pad {
    HANDLE device{};
    std::vector<BYTE> data, desc;
    struct Link {
        USHORT id;
        LONG x, y;
    };
    std::vector<Link> links;
    unsigned reports = 0, three = 0, four = 0;
    bool prepare(HANDLE d) {
        UINT z = 0;
        device = nullptr;
        links.clear();
        GetRawInputDeviceInfo(d, RIDI_PREPARSEDDATA, nullptr, &z);
        if (!z)
            return false;
        desc.resize(z);
        if (GetRawInputDeviceInfo(d, RIDI_PREPARSEDDATA, desc.data(), &z) == UINT(-1))
            return false;
        auto pp = (PHIDP_PREPARSED_DATA)desc.data();
        HIDP_CAPS c{};
        if (HidP_GetCaps(pp, &c) != HIDP_STATUS_SUCCESS)
            return false;
        std::vector<HIDP_VALUE_CAPS> v(c.NumberInputValueCaps);
        if (HidP_GetValueCaps(HidP_Input, v.data(), &c.NumberInputValueCaps, pp) != HIDP_STATUS_SUCCESS)
            return false;
        for (auto a : v)
            if (a.UsagePage == 1 && a.NotRange.Usage == 48)
                for (auto b : v)
                    if (b.LinkCollection == a.LinkCollection && b.UsagePage == 1 && b.NotRange.Usage == 49 &&
                        a.LogicalMax > 0 && b.LogicalMax > 0)
                        links.push_back({a.LinkCollection, a.LogicalMax, b.LogicalMax});
        device = d;
        return links.size() >= 3;
    }
    void read(LPARAM l, auto frame) {
        UINT z = 0;
        GetRawInputData((HRAWINPUT)l, RID_INPUT, nullptr, &z, sizeof(RAWINPUTHEADER));
        if (!z)
            return;
        data.resize(z);
        if (GetRawInputData((HRAWINPUT)l, RID_INPUT, data.data(), &z, sizeof(RAWINPUTHEADER)) != z)
            return;
        auto r = (RAWINPUT *)data.data();
        if (r->header.dwType != RIM_TYPEHID)
            return;
        if (device != r->header.hDevice && !prepare(r->header.hDevice))
            return;
        auto &hid = r->data.hid;
        auto pp = (PHIDP_PREPARSED_DATA)desc.data();
        for (DWORD i = 0; i < hid.dwCount; i++) {
            auto p = (PCHAR)(hid.bRawData + i * hid.dwSizeHid);
            auto get = [&](USHORT page, USHORT link, USHORT usage, ULONG &value) {
                return HidP_GetUsageValue(HidP_Input, page, link, usage, &value, pp, p, hid.dwSizeHid) ==
                       HIDP_STATUS_SUCCESS;
            };
            ULONG count = 0;
            if (!get(13, 0, 0x54, count))
                continue;
            float x = 0, y = 0;
            int n = 0;
            unsigned ids = 0;
            for (auto a : links) {
                USAGE u[16]{};
                ULONG size = 16, xx = 0, yy = 0, id = 0;
                if (HidP_GetUsages(HidP_Input, 13, a.id, u, &size, pp, p, hid.dwSizeHid) !=
                        HIDP_STATUS_SUCCESS ||
                    std::find(u, u + size, 0x42) == u + size || !get(1, a.id, 48, xx) ||
                    !get(1, a.id, 49, yy) || !get(13, a.id, 81, id))
                    continue;
                x += float(xx) / a.x;
                y += float(yy) / a.y;
                n++;
                ids |= 1u << (id % 32);
            }
            reports++;
            three += n == 3;
            four += n == 4;
            frame(n, x / std::max(1, n), y / std::max(1, n), ids);
        }
    }
};
struct Gesture {
    int fingers = 0, contacts = 0, axis = 0;
    bool lifting = false;
    float x = 0, y = 0, last = 0, velocity = 0;
    unsigned ids = 0;
    ULONGLONG t = 0;
    void feed(int n, float px, float py, unsigned mask, ULONGLONG now, float distance, auto emit) {
        if (n >= 4) {
            // Windows owns this sequence, including the three-contact tail.
            *this = {};
            lifting = true;
            t = now;
            return;
        }
        if (lifting) {
            if (n < 2 || now - t > 160)
                *this = {};
            else {
                t = now;
                return;
            }
        }
        // Keep the locked axis when a finger lifts. Rebase the changed centroid
        // without treating its jump as displacement or release velocity.
        if ((axis == 1 || axis == 3) && n >= fingers - 1 && (ids & mask)) {
            if (n != contacts || ids != mask) {
                x = px + (axis == 3 ? last * distance : 0.f);
                y = py + (axis == 1 ? last * distance : 0.f);
                contacts = n;
                ids = mask;
                t = now;
                velocity = 0;
                return;
            }
        } else if (n != fingers || ids != mask) {
            if (axis)
                emit(axis, last, now - t > 65 ? 0.f : velocity, true);
            *this = {};
            fingers = contacts = n;
            ids = mask;
            x = px;
            y = py;
            t = now;
            return;
        }
        if (fingers != 3)
            return;
        float dx = x - px, dy = y - py;
        if (!axis) {
            if (std::max(fabs(dx), fabs(dy)) < .008f)
                return;
            axis = fabs(dx) > fabs(dy) ? n : 1;
        }
        float d = (axis <= 2 ? dy : dx) / distance;
        if (now > t) {
            velocity = .55f * velocity + .45f * (d - last) * 1000 / float(now - t);
            t = now;
        }
        last = d;
        emit(axis, d, velocity, false);
    }
};
struct VerticalMotion {
    bool latched = false;
    int swipe(float d, bool end) {
        if (end) {
            latched = false;
            return 0;
        }
        if (latched || std::abs(d) < .16f)
            return 0;
        latched = true;
        return d > 0 ? 1 : -1;
    }
    static float direct(float start, float delta) { return std::clamp(start + delta, 0.f, 1.f); }
};
// Hysteresis: 60% to advance, below 40% to undo the same step.
inline int detent(float pos, int index, int count) {
    if (count <= 1)
        return 0;
    index = std::clamp(index, 0, count - 1);
    while (index < count - 1 && pos >= index + .60f)
        ++index;
    while (index > 0 && pos <= index - .60f)
        --index;
    return index;
}
struct Spring {
    float p = 0, v = 0, target = 0;
    bool step(float dt, float speed, float damping) {
        if (speed <= 0) {
            p = target;
            v = 0;
            return false;
        }
        for (float left = std::min(.05f, dt); left > 0; left -= .002f) {
            float t = std::min(.002f, left);
            v += ((target - p) * speed * speed - 2 * speed * damping * v) * t;
            p += v * t;
        }
        if (fabs(p - target) < .0008f && fabs(v) < .012f) {
            p = target;
            v = 0;
            return false;
        }
        return true;
    }
};
struct __declspec(uuid("4214F6FA-EB36-4E2F-9CA2-23FDC1832DF7")) Cache : IUnknown {
    STDMETHOD(Changed)(int) PURE;
    STDMETHOD(Boolean)(int, BOOL *) PURE;
    STDMETHOD(Read)(int, DWORD *) PURE;
};
inline com_ptr<Cache> cache() {
    com_ptr<IServiceProvider> provider;
    com_ptr<Cache> c;
    if (SUCCEEDED(CoCreateInstance(winrt::guid{"C2F03A33-21F5-47FA-B4BB-156362A2F239"}, nullptr,
                                   CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(provider.put()))))
        provider->QueryService(winrt::guid{"53660488-8855-460B-A9AB-5CFC6B5012CA"}, IID_PPV_ARGS(c.put()));
    return c;
}
// Only the guard process writes gesture settings. Restore missing values as missing.
struct Lease {
    static constexpr auto path = L"Software\\Microsoft\\Windows\\CurrentVersion\\PrecisionTouchPad";
    static constexpr auto journal = L"Software\\TaskViewX\\Restore";
    static constexpr LPCWSTR keys[] = {L"ThreeFingerSlideEnabled", L"FourFingerSlideEnabled"};
    com_ptr<Cache> c = cache();
    LONG read(LPCWSTR sub, int i, DWORD &d) {
        DWORD z = 4;
        return RegGetValue(HKEY_CURRENT_USER, sub, keys[i], RRF_RT_REG_DWORD, nullptr, &d, &z);
    }
    bool write(LPCWSTR sub, int i, DWORD d) {
        return !RegSetKeyValue(HKEY_CURRENT_USER, sub, keys[i], REG_DWORD, &d, 4);
    }
    bool restore() {
        bool ok = true;
        for (int i = 0; i < 2; i++) {
            DWORD old = 0, v = 0;
            if (read(journal, i, old))
                continue;
            LONG r = read(path, i, v);
            if (!r && !v) {
                if (old == MAXDWORD) {
                    if (RegDeleteKeyValue(HKEY_CURRENT_USER, path, keys[i])) {
                        ok = false;
                        continue;
                    }
                } else if (!write(path, i, old)) {
                    ok = false;
                    continue;
                }
            } else if (r && r != ERROR_FILE_NOT_FOUND) {
                ok = false;
                continue;
            }
            if (!c || FAILED(c->Changed(17 + i))) {
                ok = false;
                continue;
            }
            RegDeleteKeyValue(HKEY_CURRENT_USER, journal, keys[i]);
        }
        return ok;
    }
    bool acquire() {
        if (!c || !restore())
            return false;
        // The legacy fourth-finger journal is read only for recovery.
        {
            constexpr int i = 0;
            DWORD old = 0;
            auto r = read(path, i, old);
            if (r == ERROR_FILE_NOT_FOUND)
                old = MAXDWORD;
            else if (r || old > 100)
                return false;
            if (!write(journal, i, old) || !write(path, i, 0) || FAILED(c->Changed(17 + i)))
                return false;
            DWORD v = 1;
            if (FAILED(c->Read(17 + i, &v)) || v)
                return false;
        }
        return true;
    }
};
