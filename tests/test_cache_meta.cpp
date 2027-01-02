#include "../src/scan_cache.h"

#include <cstdio>
#include <filesystem>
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

AppEntry makeApp(const std::wstring& id, const std::wstring& name,
                 const std::wstring& path, unsigned long long size,
                 unsigned long long mtime) {
    AppEntry app;
    app.id = id;
    app.name = name;
    app.path = path;
    app.target = path;
    app.size = size;
    app.mtime_utc = mtime;
    return app;
}

} // namespace

int main() {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() /
        L"cfgbar_test_cache";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path db = dir / L"disk_scan.sqlite";

    std::vector<AppEntry> apps;
    apps.push_back(makeApp(L"disk:C:\\a.exe", L"a.exe", L"C:\\a.exe", 100, 1000));
    apps.push_back(makeApp(L"disk:C:\\b.exe", L"b.exe", L"C:\\b.exe", 200, 2000));

    check(saveDiskCache(db, apps), "save two apps");
    check(std::filesystem::exists(db), "db file created");

    std::vector<AppEntry> loadedApps;
    std::time_t scanTime = 0;
    check(loadDiskCache(db, loadedApps, scanTime), "load succeeds");
    check(loadedApps.size() == 2, "two apps loaded");
    check(scanTime > 0, "scanTime recorded");
    check(loadedApps[0].size == 100 && loadedApps[0].mtime_utc == 1000,
          "size/mtime round-trip");
    check(loadedApps[1].name == L"b.exe", "second app name round-trip");

    // Atomic save must not leave a temp file behind.
    check(!std::filesystem::exists(std::filesystem::path(db.string() + ".tmp")),
          "no leftover temp file");

    // Saving an empty list replaces the cache with zero rows.
    check(saveDiskCache(db, {}), "save empty list");
    check(loadDiskCache(db, loadedApps, scanTime), "load after empty save");
    check(loadedApps.empty(), "empty cache loads zero apps");

    // Loading a missing file fails cleanly.
    check(!loadDiskCache(dir / L"missing.sqlite", loadedApps, scanTime), "missing db fails");

    std::filesystem::remove_all(dir, ec);

    if (failures == 0) std::printf("CACHE META OK\n");
    return failures == 0 ? 0 : 1;
}
