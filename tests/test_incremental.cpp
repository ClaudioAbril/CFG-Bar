#include "../src/apps.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

namespace fs = std::filesystem;

static int failures = 0;

static void check(bool condition, const char* name) {
    std::printf("%s: %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition) ++failures;
}

static void writeFile(const fs::path& path, const char* contents) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    out << contents;
}

static void setMtime(const fs::path& path, std::time_t when) {
    std::error_code ec;
    fs::last_write_time(path, fs::file_time_type(std::chrono::seconds(when)), ec);
}

static void runScan(const fs::path& root, const std::vector<AppEntry>& previous,
                    std::vector<AppEntry>& apps,
                    unsigned long long& indexed, unsigned long long& newApps,
                    unsigned long long& changedApps, unsigned long long& unchangedApps,
                    bool& complete, const std::atomic<bool>* cancel = nullptr) {
    std::atomic<unsigned long long> i{0}, n{0}, c{0}, u{0};
    apps.clear();
    complete = scanTestRoot(root, apps, previous, i, n, c, u, cancel);
    indexed = i.load(); newApps = n.load(); changedApps = c.load(); unchangedApps = u.load();
}

int main() {
    std::error_code ec;
    const fs::path root = fs::temp_directory_path() / L"cfgbar_incremental";
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    writeFile(root / L"sub" / L"casa.exe", "MZ");
    writeFile(root / L"sub" / L"archivo.com", "COM");
    writeFile(root / L"sub" / L"leer.txt", "hola");
    writeFile(root / L"sub" / L"hola@x.com", "BAD");
    writeFile(root / L"sub" / L"contributors" / L"emails" / L"mail.com", "BAD");

    std::vector<AppEntry> first;
    unsigned long long indexed = 0, newApps = 0, changedApps = 0, unchangedApps = 0;
    bool complete = false;
    runScan(root, {}, first, indexed, newApps, changedApps, unchangedApps, complete);
    check(complete, "first scan completes");
    check(first.size() == 2, "first scan finds 2 executables");
    check(indexed == 5, "first scan indexes 5 files");
    check(newApps == 2 && changedApps == 0 && unchangedApps == 0, "first scan counts all as new");

    // Modify archivo.com: new content and newer mtime.
    writeFile(root / L"sub" / L"archivo.com", "COM2-LONGER");
    setMtime(root / L"sub" / L"archivo.com", std::time(nullptr) + 10);

    std::vector<AppEntry> second;
    runScan(root, first, second, indexed, newApps, changedApps, unchangedApps, complete);
    check(complete, "second scan completes");
    check(second.size() == 2, "second scan still finds 2 executables");
    check(newApps == 0 && changedApps == 1 && unchangedApps == 1,
          "second scan detects 1 changed, 1 unchanged");

    // Add a new executable.
    writeFile(root / L"sub" / L"nuevo.exe", "MZ");
    std::vector<AppEntry> third;
    runScan(root, second, third, indexed, newApps, changedApps, unchangedApps, complete);
    check(third.size() == 3, "third scan finds 3 executables");
    check(newApps == 1 && changedApps == 0 && unchangedApps == 2,
          "third scan detects 1 new, 2 unchanged");

    // Cancellation stops the scan before completion.
    std::atomic<bool> cancel{true};
    std::vector<AppEntry> cancelled;
    runScan(root, third, cancelled, indexed, newApps, changedApps, unchangedApps, complete, &cancel);
    check(!complete, "cancelled scan reports incomplete");

    fs::remove_all(root, ec);
    if (failures == 0) std::printf("INCREMENTAL TESTS OK\n");
    else std::printf("INCREMENTAL TESTS FAILED (%d)\n", failures);
    return failures == 0 ? 0 : 1;
}
