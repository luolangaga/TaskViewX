#include "shell.hpp"
#include <hidsdi.h>
#include <cstdio>
static int hits = 0;
LRESULT CALLBACK test(int n, WPARAM a, LPARAM b) {
    if (n >= 0 && ((KBDLLHOOKSTRUCT *)b)->vkCode == VK_TAB &&
        ((KBDLLHOOKSTRUCT *)b)->dwExtraInfo == 0x545658) {
        hits++;
        return 1;
    }
    return CallNextHookEx(nullptr, n, a, b);
}
int main(int argc, char **argv) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DesktopShell s;
    auto hr = s.connect();
    auto sync = s.sync();
    printf("build=%lu public=%d manager=%08lx sync=%08lx count=%zu current=%d collection=%d pins=%d\n",
           s.build, !!s.api, hr, sync, s.spaces.size(), s.current, !!s.views, !!s.pins);
    TOUCHPAD_PARAMETERS_V1 p{1};
    BOOL ok = SystemParametersInfo(0xae, sizeof p, &p, 0);
    printf("SPI=%d present=%d active=%d contacts=%u\n", ok, !!p.touchpadPresent, !!p.touchpadActive,
           p.maxSupportedContacts);
    HWND w = CreateWindow(L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    HANDLE token{};
    DWORD access = 0, bytes = 0;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        GetTokenInformation(token, TokenUIAccess, &access, sizeof access, &bytes);
        CloseHandle(token);
    }
    RAWINPUTDEVICE screen{13, 4, RIDEV_INPUTSINK, w};
    printf("touchpoints=%d uiaccess=%lu screenRawRegistration=%d\n", GetSystemMetrics(SM_MAXIMUMTOUCHES),
           access, RegisterRawInputDevices(&screen, 1, sizeof screen));
    if (!access) {
        BOOL accepted = RegisterPointerInputTarget(w, PT_TOUCH);
        auto err = GetLastError();
        if (accepted)
            UnregisterPointerInputTarget(w, PT_TOUCH);
        printf("pointerRedirect=%d err=%lu\n", accepted, err);
    }
    printf("RIDEV_INPUTSINK=%d\n", padSink(w));
    UINT n = 0;
    GetRawInputDeviceList(nullptr, &n, sizeof(RAWINPUTDEVICELIST));
    std::vector<RAWINPUTDEVICELIST> devices(n);
    if (GetRawInputDeviceList(devices.data(), &n, sizeof(RAWINPUTDEVICELIST)) != UINT(-1))
        for (auto d : devices) {
            RID_DEVICE_INFO i{sizeof i};
            UINT z = sizeof i;
            if (GetRawInputDeviceInfo(d.hDevice, RIDI_DEVICEINFO, &i, &z) == UINT(-1) ||
                i.dwType != RIM_TYPEHID || i.hid.usUsagePage != 13 ||
                (i.hid.usUsage != 5 && i.hid.usUsage != 4))
                continue;
            z = 0;
            GetRawInputDeviceInfo(d.hDevice, RIDI_PREPARSEDDATA, nullptr, &z);
            std::vector<BYTE> buf(z);
            GetRawInputDeviceInfo(d.hDevice, RIDI_PREPARSEDDATA, buf.data(), &z);
            auto pp = (PHIDP_PREPARSED_DATA)buf.data();
            HIDP_CAPS c{};
            HidP_GetCaps(pp, &c);
            printf("digitizer usage=%d bytes=%u links=%u values=%u\n", i.hid.usUsage, c.InputReportByteLength,
                   c.NumberLinkCollectionNodes, c.NumberInputValueCaps);
            std::vector<HIDP_VALUE_CAPS> caps(c.NumberInputValueCaps);
            HidP_GetValueCaps(HidP_Input, caps.data(), &c.NumberInputValueCaps, pp);
            for (auto v : caps)
                printf("report=%d link=%d usage=%x:%x max=%ld\n", v.ReportID, v.LinkCollection, v.UsagePage,
                       v.NotRange.Usage, v.LogicalMax);
        }
    if (argc > 1 && std::string(argv[1]) == "touch")
        return 0;
    auto hook = SetWindowsHookEx(WH_KEYBOARD_LL, test, GetModuleHandle(nullptr), 0);
    if (hook) {
        INPUT a[2]{};
        for (auto &k : a) {
            k.type = INPUT_KEYBOARD;
            k.ki.wVk = VK_TAB;
            k.ki.dwExtraInfo = 0x545658;
        }
        a[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, a, sizeof(INPUT));
        UnhookWindowsHookEx(hook);
    }
    printf("hook=%d tagged_Tab_events_suppressed=%d\n", !!hook, hits);
    if (argc > 1 && strcmp(argv[1], "--temporary") == 0 && SUCCEEDED(sync)) {
        auto prev = s.spaces[s.current];
        com_ptr<Space> temp;
        hr = s.m->Create(temp.put());
        printf("create=%08lx\n", hr);
        if (SUCCEEDED(hr) && temp) {
            s.sync();
            GUID id{};
            temp->Id(&id);
            for (int i = 0; i < int(s.spaces.size()); i++) {
                GUID g{};
                s.spaces[i]->Id(&g);
                if (g == id) {
                    printf("temporary count=%zu rename=%08lx\n", s.spaces.size(),
                           s.set(i, L"TaskViewX Test"));
                    break;
                }
            }
            printf("remove temporary=%08lx\n", s.m->Remove(temp.get(), prev.get()));
            s.sync();
            printf("after=%zu\n", s.spaces.size());
        }
    }
}
