#pragma once
#include <windows.h>
#include <winhttp.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "release_version.hpp"

namespace tvxupdate {
using namespace winrt::Windows::Data::Json;
enum class Source { GitCode, GitHub };
inline constexpr wchar_t gitCodeHost[] = L"api.gitcode.com";
inline constexpr wchar_t gitHubHost[] = L"api.github.com";
inline constexpr wchar_t gitCodePath[] = L"/api/v5/repos/luolangaga/TaskViewX/releases?direction=desc&per_page=100";
inline constexpr wchar_t gitHubPath[] = L"/repos/luolangaga/TaskViewX/releases?per_page=100";

struct Version {
    std::array<unsigned, 3> core{};
    // Release previews use a numeric tag plus prerelease=true. Explicit SemVer suffixes
    // also work; build metadata is not used to establish precedence.
    std::vector<std::wstring> pre;
    bool operator==(Version const&) const = default;
};
inline bool digit(wchar_t c) { return c >= L'0' && c <= L'9'; }
inline bool validIdentifier(std::wstring_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](wchar_t c) {
        return digit(c) || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'-';
    });
}
inline bool numeric(std::wstring_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), digit);
}
inline std::vector<std::wstring> split(std::wstring_view s) {
    std::vector<std::wstring> result;
    for (;;) {
        auto pos = s.find(L'.');
        result.emplace_back(s.substr(0, pos));
        if (pos == s.npos) return result;
        s.remove_prefix(pos + 1);
    }
}
inline std::optional<Version> parseVersion(std::wstring_view s, bool preview) {
    if (s.size() > 100 || s.empty()) return {};
    if (s.front() == L'v' || s.front() == L'V') s.remove_prefix(1);
    auto plus = s.find(L'+');
    if (plus != s.npos) {
        for (auto const& p : split(s.substr(plus + 1))) if (!validIdentifier(p)) return {};
        s = s.substr(0, plus);
    }
    auto dash = s.find(L'-');
    Version v;
    if (dash != s.npos) {
        v.pre = split(s.substr(dash + 1));
        for (auto const& p : v.pre)
            if (!validIdentifier(p) || (numeric(p) && p.size() > 1 && p.front() == L'0')) return {};
        s = s.substr(0, dash);
    }
    auto parts = split(s);
    if (parts.size() != 3) return {};
    for (size_t i = 0; i < parts.size(); ++i) {
        auto const& p = parts[i];
        if (!numeric(p) || p.size() > 9 || (p.size() > 1 && p.front() == L'0')) return {};
        for (auto c : p) v.core[i] = v.core[i] * 10 + unsigned(c - L'0');
    }
    if (preview && v.pre.empty()) v.pre.emplace_back(L"preview");
    return v;
}
inline bool older(Version const& a, Version const& b) {
    if (a.core != b.core) return a.core < b.core;
    if (a.pre.empty() != b.pre.empty()) return !a.pre.empty();
    for (size_t i = 0; i < std::min(a.pre.size(), b.pre.size()); ++i) {
        auto const& x = a.pre[i]; auto const& y = b.pre[i];
        if (x == y) continue;
        bool xn = numeric(x), yn = numeric(y);
        if (xn != yn) return xn;
        if (xn && x.size() != y.size()) return x.size() < y.size();
        return x < y;
    }
    return a.pre.size() < b.pre.size();
}
struct Release {
    Version version;
    std::wstring tag;
    bool preview{};
};
struct Result {
    enum class Status { Current, Available, Unavailable } status{Status::Unavailable};
    Source source{Source::GitCode};
    std::wstring tag;
};
inline bool hasInstaller(JsonObject const& obj, std::wstring const& tag, bool preview) {
    std::wstring stem = tag;
    if (!stem.empty() && (stem[0] == L'v' || stem[0] == L'V')) stem.erase(0, 1);
    auto standard = L"TaskViewX-" + stem + L"-x64.exe";
    auto previewName = L"TaskViewX-" + stem + L"-preview-x64.exe";
    auto assets = obj.GetNamedArray(L"assets", JsonArray{});
    for (auto const& asset : assets) {
        auto a = asset.GetObject();
        auto n = std::wstring(a.GetNamedString(L"name", L""));
        if (n == standard || (preview && n == previewName)) return true;
    }
    return false;
}
inline std::optional<Release> latest(std::wstring_view json, Source source, bool allowPreview) {
    std::optional<Release> best;
    JsonArray arr{nullptr};
    if (!JsonArray::TryParse(winrt::hstring(json), arr)) return {};
    for (auto const& value : arr) {
        try {
            auto obj = value.GetObject();
            if (obj.GetNamedBoolean(L"draft", false)) continue;
            bool pre = obj.GetNamedBoolean(L"prerelease");
            if (source == Source::GitCode && obj.HasKey(L"release_status")) {
                auto status = obj.GetNamedString(L"release_status");
                if (status != L"latest" && status != L"pre" && status != L"none") continue;
                pre = pre || status == L"pre";
            }
            auto tag = std::wstring(obj.GetNamedString(L"tag_name"));
            auto v = parseVersion(tag, pre);
            if (!v || (!allowPreview && !v->pre.empty())) continue;
            if (!hasInstaller(obj, tag, !v->pre.empty())) continue;
            if (!best || older(best->version, *v))
                best = Release{std::move(*v), std::move(tag), pre};
        } catch (winrt::hresult_error const&) {
            // Malformed individual item is not trusted.
        }
    }
    return best;
}
inline LPCWSTR releasePage(Source source) {
    return source == Source::GitCode ? L"https://gitcode.com/luolangaga/TaskViewX/releases"
                                     : L"https://github.com/luolangaga/TaskViewX/releases";
}
class InternetHandle {
    HINTERNET h{};
public:
    explicit InternetHandle(HINTERNET handle) : h(handle) {}
    InternetHandle(InternetHandle const&) = delete;
    InternetHandle& operator=(InternetHandle const&) = delete;
    ~InternetHandle() { if (h) WinHttpCloseHandle(h); }
    operator HINTERNET() const { return h; }
};
inline std::optional<std::wstring> fetch(Source source) {
    const auto start = GetTickCount64();
    InternetHandle session(WinHttpOpen(L"TaskViewX Update Checker", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session || !WinHttpSetTimeouts(session, 3000, 3000, 3000, 3000)) return {};
    InternetHandle conn(WinHttpConnect(session, source == Source::GitCode ? gitCodeHost : gitHubHost,
                                      INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!conn) return {};
    InternetHandle request(WinHttpOpenRequest(conn, L"GET", source == Source::GitCode ? gitCodePath : gitHubPath,
                                       nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!request) return {};
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD auth = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
    DWORD disabled = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof redirects) ||
        !WinHttpSetOption(request, WINHTTP_OPTION_AUTOLOGON_POLICY, &auth, sizeof auth) ||
        !WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled)) return {};
    if (!WinHttpSendRequest(request, L"Accept: application/json\r\n", DWORD(-1), nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr)) return {};
    DWORD status{}, n = sizeof status;
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                              WINHTTP_HEADER_NAME_BY_INDEX, &status, &n, WINHTTP_NO_HEADER_INDEX) ||
        status != 200) return {};
    std::string data;
    char buffer[8192];
    for (;;) {
        DWORD got{};
        if (GetTickCount64() - start > 12000 || !WinHttpReadData(request, buffer, sizeof buffer, &got))
            return {};
        if (!got) break;
        if (data.size() + got > 2 * 1024 * 1024) return {};
        data.append(buffer, got);
    }
    if (data.empty()) return {};
    auto len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), static_cast<int>(data.size()), nullptr, 0);
    if (!len) return {};
    std::wstring wide(static_cast<size_t>(len), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), static_cast<int>(data.size()), wide.data(), len))
        return {};
    return wide;
}
template <typename Fetch>
Result checkWith(Fetch get, Version const& current, bool allowPreview) {
    // Fall back when the mirror is offline, has no eligible binary release, or is
    // behind the installed version. A successful current/newer mirror is authoritative.
    for (auto source : {Source::GitCode, Source::GitHub}) {
        auto data = get(source);
        if (!data) continue;
        auto best = latest(*data, source, allowPreview);
        if (!best) continue;
        if (source == Source::GitCode && older(best->version, current)) continue;
        return {older(current, best->version) ? Result::Status::Available : Result::Status::Current,
                source, best->tag};
    }
    return {};
}
inline Result check() {
    auto current = parseVersion(currentTag, currentPreview);
    if (!current) return {};
    try { return checkWith(fetch, *current, currentPreview); } catch (...) { return {}; }
}
}
