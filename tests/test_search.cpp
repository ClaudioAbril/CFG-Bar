#include "../src/search.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char* label) {
    if (!condition) {
        std::printf("FAIL: %s\n", label);
        ++failures;
    } else {
        std::printf("PASS: %s\n", label);
    }
}

AppEntry makeApp(std::wstring name, std::wstring target) {
    AppEntry app;
    app.name = std::move(name);
    app.target = std::move(target);
    return app;
}

std::wstring firstName(const std::vector<const AppEntry*>& results) {
    return results.empty() ? L"" : results.front()->name;
}

} // namespace

int main() {
    std::vector<AppEntry> apps;
    apps.push_back(makeApp(L"Visual Studio Code", L"C:\\Apps\\code.exe"));
    apps.push_back(makeApp(L"Visual Studio", L"C:\\Apps\\devenv.exe"));
    apps.push_back(makeApp(L"Notepad", L"C:\\Windows\\notepad.exe"));
    AppEntry whatsapp = makeApp(L"WhatsApp", L"C:\\Apps\\WhatsApp.exe");
    whatsapp.pinned = true;
    apps.push_back(whatsapp);
    AppEntry calc = makeApp(L"Calculator", L"C:\\Windows\\calc.exe");
    calc.recent = true;
    apps.push_back(calc);

    // Prepared index path.
    for (auto& app : apps) prepareSearchIndex(app);

    auto r = searchApps(L"visual", apps);
    check(!r.empty() && firstName(r) == L"Visual Studio", "visual -> Visual Studio first");
    check(r.size() == 2, "visual -> 2 results");

    r = searchApps(L"whatsapp", apps);
    check(r.size() == 1 && firstName(r) == L"WhatsApp", "whatsapp -> single result");

    r = searchApps(L"cod", apps);
    check(!r.empty() && firstName(r) == L"Visual Studio Code", "cod -> Visual Studio Code first");

    r = searchApps(L"", apps);
    check(!r.empty() && firstName(r) == L"WhatsApp", "empty query -> pinned first");
    check(r.size() == 5, "empty query -> all apps");

    r = searchApps(L"zzz-no-match", apps);
    check(r.empty(), "no match -> empty");

    // Unprepared entries must still search correctly (fallback path).
    std::vector<AppEntry> raw;
    raw.push_back(makeApp(L"Terminal", L"C:\\Apps\\wt.exe"));
    r = searchApps(L"term", raw);
    check(r.size() == 1 && firstName(r) == L"Terminal", "unprepared fallback works");

    // prepareSearchIndex is idempotent.
    prepareSearchIndex(apps[0]);
    prepareSearchIndex(apps[0]);
    r = searchApps(L"visual", apps);
    check(!r.empty() && firstName(r) == L"Visual Studio", "idempotent prepare keeps ranking");

    if (failures == 0) std::printf("SEARCH TESTS OK\n");
    return failures == 0 ? 0 : 1;
}
