#include "touch.hpp"
#include "minimize_pose.hpp"
#include <cstdio>
int main(int argc, char **argv) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto c = cache();
    printf("cache=%d\n", !!c);
    if (c)
        for (int i : {17, 18}) {
            DWORD v = 0;
            auto hr = c->Read(i, &v);
            printf("setting %d hr=%08lx value=%lu\n", i, hr, v);
        }
    for (int id = -1; id <= 4; ++id)
        if (useGenie(false, id) || useGenie(true, id) != (id == 3))
            return 40;
    puts("Windows default and legacy profile mapping PASS");
    for (int step = 0; step <= 100; step++) {
        Funnel f(step / 100.f);
        if (f.bottom < f.top || f.opacity < 0 || f.opacity > 1)
            return 43;
        for (int i = 0; i < 100; i++) {
            float a = i / 100.f, b = (i + 1) / 100.f;
            if (f.pinch(a) > f.pinch(b) || f.edge(a, 100, 500, 800) > f.edge(b, 100, 500, 800) ||
                f.edge(a, 700, 200, 0) < f.edge(b, 700, 200, 0))
                return 44;
        }
    }
    puts("Genie edges and pinch PASS");
    VerticalMotion mode;
    if (mode.swipe(.1f, false) || mode.swipe(.2f, false) != 1 || mode.swipe(.8f, false) ||
        mode.swipe(-.4f, false) || mode.swipe(0, true) || mode.swipe(-.3f, false) != -1)
        return 10;
    for (int i = 0; i <= 100; i++) {
        float x = i * .01f;
        if (fabs(VerticalMotion::direct(0, x) - x) > 1e-6 ||
            fabs(VerticalMotion::direct(1, x - 1) - x) > 1e-6)
            return 11;
    }
    puts("101 vertical positions / one swipe latch PASS");
    Gesture g;
    float d = 0;
    int calls = 0;
    auto emit = [&](int axis, float p, float, bool end) {
        if (axis != 1 || (end && calls != 3))
            abort();
        calls++;
        d = p;
    };
    for (float y : {.6f, .4f, .4f, .5f})
        g.feed(3, .3f, y, 7, 100 + calls * 16, .4f, emit);
    if (fabs(d - .25f) > .001f)
        return 2;
    g.feed(0, 0, 0, 0, 300, .4f, emit);
    if (calls != 4)
        return 3;
    for (int hz : {60, 120, 144, 165, 240}) {
        Spring s{0, 0, 1};
        for (int i = 0; i < hz; i++) {
            if (i == hz / 4)
                s.target = 0;
            s.step(1.f / hz, 24, .86f);
        }
        if (s.p != 0 || s.v != 0)
            return 4;
    }
    printf("pause reverse release spring PASS\n");
    Gesture vertical;
    int releases = 0;
    float travel = 0;
    auto track = [&](int axis, float pos, float, bool end) {
        if (axis != 1)
            abort();
        travel = pos;
        releases += end;
    };
    vertical.feed(3, .4f, .7f, 7, 1, .25f, track);
    vertical.feed(3, .4f, .65f, 7, 16, .25f, track);
    vertical.feed(2, .7f, .5f, 3, 22, .25f, track);
    vertical.feed(3, .4f, .62f, 7, 30, .25f, track);
    vertical.feed(3, .4f, .47f, 7, 48, .25f, track);
    vertical.feed(0, 0, 0, 0, 55, .25f, track);
    if (releases != 1 || fabs(travel - .8f) > .001f)
        return 81;
    puts("vertical contact dropout PASS");
    Gesture native;
    int received = 0;
    auto observe = [&](int, float, float, bool) { ++received; };
    for (int n : {4, 4, 4, 3, 3, 2, 1, 0})
        native.feed(n, .2f * n, .5f, (1u << n) - 1, GetTickCount64(), .28f, observe);
    if (received != 0)
        return 35;
    puts("four horizontal and release tail ignored PASS");
    Gesture four;
    int down = 0, up = 0;
    auto sense = [&](int axis, float delta, float, bool end) {
        if (axis == 2 && end && delta < -.19f)
            down++;
        if (axis == 1 && delta > 0)
            up++;
    };
    four.feed(4, .5f, .4f, 15, 1, .28f, sense);
    four.feed(4, .5f, .6f, 15, 12, .28f, sense);
    four.feed(3, .5f, .6f, 7, 25, .28f, sense);
    four.feed(3, .5f, .6f, 7, 450, .28f, sense);
    four.feed(3, .5f, .4f, 7, 475, .28f, sense);
    if (down != 0 || up != 1)
        return 8;
    puts("native four, ignore release tail, recover three PASS");
    for (int fingers : {3}) {
        Gesture drag;
        float pos = 0;
        int releases = 0, wrong = 0;
        auto record = [&](int axis, float d, float, bool end) {
            wrong += axis != fingers;
            pos = d;
            releases += end;
        };
        int mask = (1 << fingers) - 1;
        drag.feed(fingers, .5f, .5f, mask, 0, .25f, record);
        drag.feed(fingers, .7f, .5f, mask, 12, .25f, record);
        drag.feed(fingers - 1, .45f, .4f, mask >> 1, 20, .25f, record);
        drag.feed(fingers - 1, .45f, .4f, mask >> 1, 220, .25f, record);
        if (releases || fabs(pos + .8f) > .001f)
            return 31;
        drag.feed(fingers - 1, .15f, .4f, mask >> 1, 230, .25f, record);
        if (releases || fabs(pos - .4f) > .001f)
            return 32;
        drag.feed(fingers, .35f, .5f, mask, 240, .25f, record);
        drag.feed(fingers, .25f, .5f, mask, 250, .25f, record);
        drag.feed(1, .2f, .5f, 1, 260, .25f, record);
        drag.feed(0, 0, 0, 0, 265, .25f, record);
        if (wrong || releases != 1 || fabs(pos - .8f) > .001f)
            return 33;
        printf("%d -> %d -> %d pause, reverse, single release PASS\n", fingers, fingers - 1, fingers);
    }
    fflush(stdout);
    if (argc < 2)
        return 0;
    HWND w = CreateWindow(L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    bool screen = !strcmp(argv[1], "screen");
    RAWINPUTDEVICE dev{13, 4, RIDEV_INPUTSINK, w};
    if (screen ? !RegisterRawInputDevices(&dev, 1, sizeof dev) : !padSink(w))
        return 5;
    Pad pad;
    MSG msg{};
    SetTimer(w, 1, 120000, nullptr);
    while (GetMessage(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_TIMER)
            break;
        if (msg.message == WM_INPUT)
            pad.read(msg.lParam, [&](int, float, float, unsigned) {
                if (screen && (pad.reports == 1 || pad.reports % 20 == 0)) {
                    printf("%u reports, 3=%u 4=%u\n", pad.reports, pad.three, pad.four);
                    fflush(stdout);
                }
            });
        DispatchMessage(&msg);
    }
    printf("120s background reports=%u three=%u four=%u\n", pad.reports, pad.three, pad.four);
}
