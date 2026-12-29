#include "update.hpp"
#include <iostream>
using namespace tvxupdate;
int main(int argc, char**) {
    winrt::init_apartment();
    int errors = 0, checks = 0;
    auto test = [&](bool pass, char const* msg) {
        ++checks;
        if (!pass) { ++errors; std::cerr << "FAILED: " << msg << '\n'; }
    };
    auto ver = [](std::wstring_view s, bool pre = false) { return parseVersion(s, pre).value(); };
    test(!parseVersion(L"v1.2", false) && !parseVersion(L"v01.2.3", false) && !parseVersion(L"1.2.3-alpha..1", false)
         && !parseVersion(L"1.2.3-001", false) && !parseVersion(L"1.2.3+", false) && !parseVersion(L"1.2.3/", false), "malformed tags");
    test(older(ver(L"0.9.0"), ver(L"0.10.0")), "numeric major/minor/patch");
    test(older(ver(L"v0.12.0", true), ver(L"0.12.0")), "stable supersedes same preview");
    test(older(ver(L"1.0.0-preview.2"), ver(L"1.0.0-preview.10")), "numeric prerelease");
    test(!older(ver(L"1.0.0+test"), ver(L"1.0.0+2")), "build metadata ignored");
    auto one = [](std::wstring tag, std::wstring asset, std::wstring fields) {
        return L"{\"tag_name\":\"" + tag + L"\",\"assets\":[{\"name\":\"" + asset + L"\"}]," + fields + L"}";
    };
    const std::wstring preview = LR"("prerelease":true,"draft":false)";
    const std::wstring stable = LR"("prerelease":false,"draft":false)";
    const auto equal = one(L"v0.12.0", L"TaskViewX-0.12.0-preview-x64.exe", preview);
    const auto newer = one(L"v0.13.0", L"TaskViewX-0.13.0-preview-x64.exe", preview);
    const auto old = one(L"v0.11.0", L"TaskViewX-0.11.0-preview-x64.exe", preview);
    const auto stableSame = one(L"v0.12.0", L"TaskViewX-0.12.0-x64.exe", stable);
    const auto draft = one(L"v9.0.0", L"TaskViewX-9.0.0-x64.exe", LR"("prerelease":false,"draft":true)");
    const auto noInstaller = one(L"v8.0.0", L"TaskViewX-8.0.0-source.zip", stable);
    const auto gitPre = one(L"v0.13.0", L"TaskViewX-0.13.0-preview-x64.exe", LR"("prerelease":false,"release_status":"pre")");
    const auto gitOrdinary = one(L"v0.12.0", L"TaskViewX-0.12.0-x64.exe", LR"("prerelease":false,"release_status":"none")");
    const auto gitOrdinaryPreview = one(L"v0.13.0", L"TaskViewX-0.13.0-preview-x64.exe", LR"("prerelease":true,"release_status":"none")");
    const auto gitDraft = one(L"v8.0.0", L"TaskViewX-8.0.0-x64.exe", LR"("prerelease":false,"release_status":"draft")");
    auto arr = [](std::wstring const& s) { return L"[" + s + L"]"; };
    auto pick = latest(arr(equal + L"," + newer + L"," + draft + L"," + noInstaller), Source::GitHub, true);
    test(pick && pick->tag == L"v0.13.0", "highest eligible binary not draft/source");
    pick = latest(arr(stableSame + L"," + newer), Source::GitHub, false);
    test(pick && pick->tag == L"v0.12.0", "stable ignores preview");
    test(!latest(arr(gitDraft), Source::GitCode, true), "GitCode draft ignored");
    test(latest(arr(gitOrdinary), Source::GitCode, false).has_value(), "GitCode non-promoted stable release");
    test(latest(arr(gitOrdinaryPreview), Source::GitCode, true).has_value() && !latest(arr(gitOrdinaryPreview), Source::GitCode, false), "GitCode non-promoted preview respects channel");
    test(latest(arr(gitPre), Source::GitCode, true).has_value(), "GitCode preview status");
    test(!latest(L"<html>failure</html>", Source::GitCode, true), "invalid JSON ignored");
    auto current = ver(L"0.12.0", true);
    auto run = [&](std::optional<std::wstring> primary, std::optional<std::wstring> secondary, int expectedCalls,
                   Result::Status status, Source source) {
        int calls = 0;
        auto r = checkWith([&](Source s) {
            ++calls;
            return s == Source::GitCode ? primary : secondary;
        }, current, true);
        test(calls == expectedCalls && r.status == status && r.source == source, "fallback/result");
    };
    run(arr(equal), arr(newer), 1, Result::Status::Current, Source::GitCode);
    run(std::nullopt, arr(newer), 2, Result::Status::Available, Source::GitHub);
    run(arr(old), arr(stableSame), 2, Result::Status::Available, Source::GitHub);
    run(arr(noInstaller), arr(equal), 2, Result::Status::Current, Source::GitHub);
    run(L"[]", arr(old), 2, Result::Status::Current, Source::GitHub);
    run(std::nullopt, L"[]", 2, Result::Status::Unavailable, Source::GitCode);
    std::cout << checks-errors << "/" << checks << " updater checks passed\n";
    if (argc > 1) {
        auto r = check();
        std::wcout << L"Live public release lookup: source=" << (r.source == Source::GitCode ? L"GitCode" : L"GitHub")
                   << L" status=" << static_cast<int>(r.status) << L" tag=" << r.tag << L"\n";
        if (r.status == Result::Status::Unavailable) ++errors;
    }
    return errors ? 1 : 0;
}