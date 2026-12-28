#pragma once
#include <windows.h>
#include <inspectable.h>
#include <winstring.h>
#include <shobjidl.h>
#include <servprov.h>
#include <propkey.h>
#include <propsys.h>
#include <shellapi.h>
#include <winrt/base.h>
#include <vector>
#include <string>
using std::wstring;
using winrt::com_ptr;
// Private DesktopShell ABI. Never use a nearby IID as a fallback.
struct __declspec(uuid("3F07F4BE-B107-441A-AF0F-39D82529072C")) Space : IUnknown {
    STDMETHOD(Visible)(IUnknown *, BOOL *) PURE;
    STDMETHOD(Id)(GUID *) PURE;
    STDMETHOD(Name)(HSTRING *) PURE;
    STDMETHOD(Wallpaper)(HSTRING *) PURE;
};
struct __declspec(uuid("53F5CA0B-158F-4124-900C-057158060B27")) Manager : IUnknown {
    STDMETHOD(Count)(UINT *) PURE;
    STDMETHOD(Send)(IUnknown *, Space *) PURE;
    STDMETHOD(Can)(IUnknown *, BOOL *) PURE;
    STDMETHOD(Current)(Space **) PURE;
    STDMETHOD(List)(IObjectArray **) PURE;
    STDMETHOD(Adjacent)(Space *, int, Space **) PURE;
    STDMETHOD(Go)(Space *) PURE;
    STDMETHOD(GoMove)(Space *) PURE;
    STDMETHOD(Create)(Space **) PURE;
    STDMETHOD(Reorder)(Space *, int) PURE;
    STDMETHOD(Remove)(Space *, Space *) PURE;
    STDMETHOD(Find)(GUID *, Space **) PURE;
    STDMETHOD(Views)(Space *, IObjectArray **, IObjectArray **) PURE;
    STDMETHOD(Rename)(Space *, HSTRING) PURE;
    STDMETHOD(SetWallpaper)(Space *, HSTRING) PURE;
};
struct __declspec(uuid("1841C6D7-4F9D-42C0-AF41-8747538F10E5")) Collection : IUnknown {
    STDMETHOD(All)(IObjectArray **) PURE;
    STDMETHOD(Order)(IObjectArray **) PURE;
    STDMETHOD(ByApp)(LPCWSTR, IObjectArray **) PURE;
    STDMETHOD(View)(HWND, IUnknown **) PURE;
};
struct __declspec(uuid("4CE81583-1E4C-4632-A621-07A53543148F")) Pins : IUnknown {
    STDMETHOD(App)(LPCWSTR, BOOL *) PURE;
    STDMETHOD(AddApp)(LPCWSTR) PURE;
    STDMETHOD(DelApp)(LPCWSTR) PURE;
    STDMETHOD(Check)(IUnknown *, BOOL *) PURE;
    STDMETHOD(Add)(IUnknown *) PURE;
    STDMETHOD(Del)(IUnknown *) PURE;
};
// Application view ABI, including the three IInspectable slots.
struct __declspec(uuid("372E1D3B-38D3-42E4-A15B-8AB2B178F513")) WindowView : IInspectable {
    STDMETHOD(Focus)() PURE;
    STDMETHOD(SwitchTo)() PURE;
    STDMETHOD(TryBack)(IUnknown *) PURE;
    STDMETHOD(Thumbnail)(HWND *) PURE;
};
struct DesktopShell {
    HRESULT activateView(HWND h) {
        if (!views || build != 26300)
            return E_NOINTERFACE;
        com_ptr<IUnknown> obj;
        if (FAILED(views->View(h, obj.put())) || !obj)
            return E_FAIL;
        auto view = obj.try_as<WindowView>();
        HWND thumbnail{};
        if (!view || FAILED(view->Thumbnail(&thumbnail)) || thumbnail != h)
            return E_FAIL;
        BOOL onDesktop = FALSE;
        if (!api || FAILED(api->IsWindowOnCurrentVirtualDesktop(h, &onDesktop)) || !onDesktop)
            return E_FAIL;
        return view->SwitchTo();
    }
    com_ptr<IVirtualDesktopManager> api;
    com_ptr<Manager> m;
    com_ptr<Collection> views;
    com_ptr<Pins> pins;
    std::vector<com_ptr<Space>> spaces;
    std::vector<wstring> names, walls;
    std::vector<GUID> ids;
    int current = -1;
    DWORD build = 0;
    HRESULT connect() {
        api = nullptr;
        m = nullptr;
        views = nullptr;
        pins = nullptr;
        CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(api.put()));
        OSVERSIONINFOW os{sizeof os};
        using Version = LONG(WINAPI *)(OSVERSIONINFOW *);
        auto version = reinterpret_cast<Version>(GetProcAddress(GetModuleHandle(L"ntdll"), "RtlGetVersion"));
        if (!version || version(&os))
            return E_FAIL;
        build = os.dwBuildNumber;
        if (build != 26100 && build != 26200 && build != 26300)
            return E_NOTIMPL;
        com_ptr<IServiceProvider> sp;
        HRESULT hr = CoCreateInstance(winrt::guid{"C2F03A33-21F5-47FA-B4BB-156362A2F239"}, nullptr,
                                      CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(sp.put()));
        if (FAILED(hr))
            return hr;
        sp->QueryService(__uuidof(Collection), IID_PPV_ARGS(views.put()));
        sp->QueryService(winrt::guid{"B5A399E7-1C87-46B8-88E9-FC5747B171BD"}, IID_PPV_ARGS(pins.put()));
        return sp->QueryService(winrt::guid{"C5E0CDCA-7B6E-41B2-9FC4-D93975CC467B"}, IID_PPV_ARGS(m.put()));
    }
    // Only publish a complete snapshot. Explorer may temporarily give us a
    // current ID that isn't in the enumerated list during a desktop transition.
    HRESULT sync() {
        DesktopShell next;
        next.api = api;
        next.m = m;
        next.views = views;
        next.pins = pins;
        next.build = build;
        auto hr = next.readSnapshot();
        if (FAILED(hr)) {
            hr = next.connect();
            if (SUCCEEDED(hr))
                hr = next.readSnapshot();
        }
        if (SUCCEEDED(hr))
            *this = std::move(next);
        return hr;
    }
    HRESULT readSnapshot() {
        spaces.clear();
        names.clear();
        walls.clear();
        ids.clear();
        current = -1;
        com_ptr<Space> here;
        com_ptr<IObjectArray> list;
        GUID id{};
        UINT n = 0;
        if (!m || FAILED(m->Current(here.put())) || !here || FAILED(here->Id(&id)) ||
            FAILED(m->List(list.put())) || !list || FAILED(list->GetCount(&n)))
            return E_FAIL;
        for (UINT i = 0; i < n; i++) {
            com_ptr<Space> s;
            GUID g{};
            HSTRING h{};
            if (FAILED(list->GetAt(i, IID_PPV_ARGS(s.put()))) || !s || FAILED(s->Id(&g)))
                return E_FAIL;
            if (g == id)
                current = int(i);
            s->Name(&h);
            names.emplace_back(WindowsGetStringRawBuffer(h, nullptr));
            WindowsDeleteString(h);
            if (names.back().empty())
                names.back() = L"桌面 " + std::to_wstring(i + 1);
            HSTRING wallpaper{};
            s->Wallpaper(&wallpaper);
            walls.emplace_back(WindowsGetStringRawBuffer(wallpaper, nullptr));
            WindowsDeleteString(wallpaper);
            if (walls.back().empty()) {
                wchar_t file[MAX_PATH]{};
                SystemParametersInfo(SPI_GETDESKWALLPAPER, MAX_PATH, file, 0);
                walls.back() = file;
            }
            ids.push_back(g);
            spaces.push_back(s);
        }
        return current < 0 ? E_FAIL : S_OK;
    }

    HRESULT selectDesktop(GUID target) {
        if (!m)
            return E_NOINTERFACE;
        com_ptr<Space> destination;
        HRESULT result = m->Find(&target, destination.put());
        if (FAILED(result) || !destination)
            return FAILED(result) ? result : E_FAIL;
        GUID found{};
        if (FAILED(destination->Id(&found)) || found != target)
            return E_UNEXPECTED;
        return m->Go(destination.get());
    }
    HRESULT set(int i, const wstring &value, bool wall = false) {
        if (i < 0 || i >= int(spaces.size()))
            return E_INVALIDARG;
        HSTRING h{};
        auto hr = WindowsCreateString(value.c_str(), UINT(value.size()), &h);
        if (FAILED(hr))
            return hr;
        hr = wall ? m->SetWallpaper(spaces[i].get(), h) : m->Rename(spaces[i].get(), h);
        WindowsDeleteString(h);
        return hr;
    }
    HRESULT pinned(HWND w, BOOL *state) {
        com_ptr<IUnknown> v;
        if (!views || !pins || FAILED(views->View(w, v.put())) || !v)
            return E_FAIL;
        return pins->Check(v.get(), state);
    }
    HRESULT pinApp(HWND w, BOOL *query = nullptr) {
        if (!pins)
            return E_NOINTERFACE;
        com_ptr<IPropertyStore> store;
        if (FAILED(SHGetPropertyStoreForWindow(w, IID_PPV_ARGS(store.put()))))
            return E_FAIL;
        PROPVARIANT value{};
        HRESULT hr = store->GetValue(PKEY_AppUserModel_ID, &value);
        if (SUCCEEDED(hr) && value.vt == VT_LPWSTR && value.pwszVal && *value.pwszVal) {
            BOOL pinned = FALSE;
            hr = pins->App(value.pwszVal, &pinned);
            if (query)
                *query = pinned;
            else if (SUCCEEDED(hr))
                hr = pinned ? pins->DelApp(value.pwszVal) : pins->AddApp(value.pwszVal);
        } else
            hr = E_NOTIMPL;
        PropVariantClear(&value);
        return hr;
    }
    HRESULT move(HWND w, int i) {
        com_ptr<IUnknown> v;
        if (!views || !m || FAILED(views->View(w, v.put())) || !v)
            return E_FAIL;
        if (i >= 0 && i < int(spaces.size()))
            return m->Send(v.get(), spaces[i].get());
        BOOL b{};
        if (i != -1 || !pins || FAILED(pins->Check(v.get(), &b)))
            return E_FAIL;
        return b ? pins->Del(v.get()) : pins->Add(v.get());
    }
};
inline BOOL padSink(HWND w) {
    RAWINPUTDEVICE d{13, 5, RIDEV_INPUTSINK | RIDEV_DEVNOTIFY, w};
    return RegisterRawInputDevices(&d, 1, sizeof d);
}
