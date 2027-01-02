#include "apps.h"

#include <cstdio>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::wstring trim(const std::wstring& value) {
    const std::wstring ws = L" \t\r\n";
    const auto first = value.find_first_not_of(ws);
    if (first == std::wstring::npos) return L"";
    const auto last = value.find_last_not_of(ws);
    return value.substr(first, last - first + 1);
}

std::wstring expandEnv(const std::wstring& value) {
    wchar_t buffer[32768];
    const DWORD length = ExpandEnvironmentStringsW(value.c_str(), buffer, _countof(buffer));
    if (length == 0) return value;
    if (length > _countof(buffer)) {
        std::vector<wchar_t> large(length);
        if (ExpandEnvironmentStringsW(value.c_str(), large.data(), length) > 0) {
            return std::wstring(large.data());
        }
        return value;
    }
    return std::wstring(buffer);
}

bool isFile(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring stripIconIndex(std::wstring icon) {
    const auto comma = icon.find_last_of(L',');
    if (comma != std::wstring::npos) icon = icon.substr(0, comma);
    return trim(icon);
}

bool isInstallerName(const std::wstring& name) {
    static const wchar_t* words[] = {
        L"installer", L"setup", L"update", L"clicktorun", L"package cache",
        L"web install", L"launcher"
    };
    const auto lower = [&]() {
        std::wstring value = name;
        for (auto& c : value) c = static_cast<wchar_t>(towlower(c));
        return value;
    }();
    for (const auto* word : words) {
        if (lower.find(word) != std::wstring::npos) return true;
    }
    return false;
}

bool readString(HKEY key, const wchar_t* name, std::wstring& value) {
    DWORD type = 0;
    DWORD size = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS) return false;
    if (size == 0) {
        value.clear();
        return true;
    }
    std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1, L'\0');
    if (RegQueryValueExW(key, name, nullptr, &type,
                        reinterpret_cast<LPBYTE>(buffer.data()), &size) != ERROR_SUCCESS) {
        return false;
    }
    value.assign(buffer.data(), size / sizeof(wchar_t));
    if (!value.empty() && value.back() == L'\0') value.pop_back();
    return true;
}

void addApp(std::vector<AppEntry>& apps, std::unordered_set<std::wstring>& seen, AppEntry app) {
    if (app.name.empty()) return;
    if (seen.count(app.id)) return;
    seen.insert(app.id);
    apps.push_back(std::move(app));
}

void scanStartMenu(const fs::path& dir, std::vector<AppEntry>& apps, std::unordered_set<std::wstring>& seen) {
    std::error_code error;
    if (!fs::exists(dir, error)) return;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, error), end;
         it != end; it.increment(error)) {
        if (error) {
            error.clear();
            continue;
        }
        if (!it->is_regular_file(error)) continue;
        if (it->path().extension().wstring() != L".lnk") continue;
        AppEntry app;
        app.id = L"lnk:" + it->path().wstring();
        app.name = it->path().stem().wstring();
        app.target = it->path().wstring();
        app.kind = L"shortcut";
        app.group = L"Inicio";
        addApp(apps, seen, std::move(app));
    }
}

void collectRegistryKey(HKEY root, const wchar_t* subkey,
                       std::vector<AppEntry>& apps, std::unordered_set<std::wstring>& seen) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &key) != ERROR_SUCCESS) return;

    for (DWORD index = 0;; ++index) {
        wchar_t name[512];
        DWORD nameLength = sizeof(name);
        const LONG result = RegEnumKeyExW(key, index, name, &nameLength, nullptr, nullptr, nullptr, nullptr);
        if (result != ERROR_SUCCESS) break;

        HKEY subkeyHandle = nullptr;
        if (RegOpenKeyExW(key, name, 0, KEY_READ, &subkeyHandle) != ERROR_SUCCESS) continue;

        std::wstring display;
        std::wstring icon;
        std::wstring install;
        std::wstring publisher;
        readString(subkeyHandle, L"DisplayName", display);
        readString(subkeyHandle, L"DisplayIcon", icon);
        readString(subkeyHandle, L"InstallLocation", install);
        readString(subkeyHandle, L"Publisher", publisher);

        if (!display.empty() && !isInstallerName(display)) {
            std::wstring target;
            if (!icon.empty()) {
                icon = stripIconIndex(icon);
                icon = expandEnv(icon);
                if (icon.size() >= 4 &&
                    (icon.ends_with(L".exe") || icon.ends_with(L".lnk")) &&
                    isFile(icon)) {
                    target = icon;
                }
            }
            if (target.empty() && !install.empty()) {
                const DWORD attributes = GetFileAttributesW(install.c_str());
                if (attributes != INVALID_FILE_ATTRIBUTES &&
                    (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                    target = install;
                }
            }

            if (!target.empty()) {
                AppEntry app;
                app.id = L"reg:" + display + L":" + target;
                app.name = display;
                app.publisher = publisher;
                app.target = target;
                app.kind = L"registry";
                app.group = L"Registro";
                addApp(apps, seen, std::move(app));
            }
        }
        RegCloseKey(subkeyHandle);
    }
    RegCloseKey(key);
}

std::vector<std::wstring> split(const std::wstring& value, wchar_t separator) {
    std::vector<std::wstring> parts;
    std::wstring current;
    for (const wchar_t c : value) {
        if (c == separator) {
            parts.push_back(trim(current));
            current.clear();
        } else {
            current += c;
        }
    }
    parts.push_back(trim(current));
    return parts;
}

void loadConfig(std::vector<AppEntry>& apps, std::unordered_set<std::wstring>& seen) {
    wchar_t modulePath[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
    if (length == 0) return;
    fs::path configPath = fs::path(modulePath).parent_path() / L"config" / L"apps.txt";
    if (!fs::exists(configPath)) return;

    std::wstring line;
    std::wifstream in(configPath);
    if (!in) return;
    int index = 0;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == L'#') continue;
        const auto fields = split(line, L'|');
        if (fields.size() < 3) continue;

        AppEntry app;
        app.name = fields[0].empty() ? L"App " + std::to_wstring(index + 1) : fields[0];
        app.kind = fields.size() > 1 && !fields[1].empty() ? fields[1] : L"portable";
        app.target = fields.size() > 2 ? fields[2] : L"";
        app.command = fields.size() > 3 ? fields[3] : L"";
        if (fields.size() > 4 && !fields[4].empty()) {
            for (const auto& arg : split(fields[4], L';')) {
                if (!arg.empty()) app.args.push_back(arg);
            }
        }
        app.admin = fields.size() > 5 && fields[5] == L"1";
        if (fields.size() > 6) {
            for (const auto& alias : split(fields[6], L',')) {
                if (!alias.empty()) app.aliases.push_back(alias);
            }
        }
        if (app.kind == L"script" && app.command.empty() && app.target.ends_with(L".ps1")) {
            auto originalArgs = std::move(app.args);
            app.command = L"powershell.exe";
            app.args = {L"-NoProfile", L"-NonInteractive", L"-ExecutionPolicy", L"Bypass", L"-File", app.target};
            app.args.insert(app.args.end(), originalArgs.begin(), originalArgs.end());
        }
        app.id = L"cfg:" + app.name + L":" + (app.target + app.command);
        app.group = fields.size() > 7 && !fields[7].empty() ? fields[7] : (app.kind == L"script" ? L"Scripts" : L"Personalizadas");
        addApp(apps, seen, std::move(app));
        ++index;
    }
}

bool isExecutableExtension(const std::wstring& extension) {
    return extension == L".exe" || extension == L".com" || extension == L".bat" ||
           extension == L".ps1";
}

std::wstring lowerExtension(const fs::path& path) {
    std::wstring extension = path.extension().wstring();
    for (auto& character : extension) character = static_cast<wchar_t>(towlower(character));
    return extension;
}

bool isExecutableFile(const fs::path& path, const std::wstring& extension,
                      const std::wstring& pathString) {
    if (extension == L".com") {
        if (path.filename().wstring().find(L'@') != std::wstring::npos) return false;
        if (pathString.find(L"contributors") != std::wstring::npos &&
            pathString.find(L"emails") != std::wstring::npos) return false;
        return true;
    }
    return true;
}

bool isReparsePoint(const fs::path& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

bool shouldSkipDirectory(const fs::path& path) {
    static const wchar_t* skippedNames[] = {
        L"$Recycle.Bin", L"System Volume Information", L"Config.Msi", L"Recovery",
        L"$WinREAgent", L"Temp", L"Temporary Internet Files", L"Windows", L"WinSxS",
        L"node_modules", L".pnpm", L"pnpm-store", L"pnpm-cache", L"uv", L"archive-v0",
        L"site-packages", L"dist-packages", L"venv", L".venv", L".vscode", L".gradle",
        L".nuget", L".unsloth", L".zcode", L".cache", L"Cache", L"CacheStorage",
        L"Code Cache", L"IndexedDB", L"Service Worker", L"ScriptCache", L"GPUCache",
        L"User Data", L"electron-builder"
    };
    const auto name = path.filename().wstring();
    for (const auto* skipped : skippedNames) {
        if (name == skipped) return true;
    }

    static const wchar_t* windowsSystemDirs[] = {
        L"System32", L"SysWOW64", L"WinSxS", L"servicing", L"SoftwareDistribution"
    };
    if (path.parent_path().filename().wstring() == L"Windows") {
        for (const auto* directory : windowsSystemDirs) {
            if (name == directory) return true;
        }
    }

    return false;
}

} // namespace

struct DirectoryTracker {
    std::unordered_set<std::wstring> canonicalPaths;
    std::unordered_set<std::wstring> lexicalPaths;
    std::mutex mutex;

    static std::wstring keyOf(const fs::path& path) {
        std::wstring key = path.wstring();
        for (auto& c : key) c = static_cast<wchar_t>(towlower(c));
        return key;
    }

    bool mark(const fs::path& path) {
        // Canonicalization (syscalls) runs outside the lock; only the hash
        // inserts are serialized, so workers stop waiting on each other.
        const fs::path lexical = fs::absolute(path).lexically_normal();
        std::error_code canonicalError;
        const fs::path canonical = fs::weakly_canonical(path, canonicalError);
        const fs::path resolved = canonicalError ? lexical : canonical;

        std::lock_guard<std::mutex> lock(mutex);
        const std::wstring lexicalKey = keyOf(lexical);
        if (!lexicalPaths.insert(lexicalKey).second) return false;
        if (!canonicalPaths.insert(keyOf(resolved)).second) {
            lexicalPaths.erase(lexicalKey);
            return false;
        }
        return true;
    }
};

struct FileMeta {
    unsigned long long size = 0;
    unsigned long long mtime_utc = 0;
    bool valid = false;
};

FileMeta readFileMeta(const fs::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) == 0) return {};
    FileMeta meta;
    meta.size = (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) |
                static_cast<unsigned long long>(data.nFileSizeLow);
    meta.mtime_utc = (static_cast<unsigned long long>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                     static_cast<unsigned long long>(data.ftLastWriteTime.dwLowDateTime);
    meta.valid = true;
    return meta;
}

bool isPermissionError(const std::error_code& error) {
    // Windows may report protected directories to directory_iterator as invalid argument.
    return error.value() == ERROR_ACCESS_DENIED ||
           error.value() == ERROR_SHARING_VIOLATION ||
           error.value() == 22;
}

bool scanDirectory(const fs::path& directory, std::vector<AppEntry>& apps,
                   std::unordered_set<std::wstring>& seen, bool& stopped,
                   std::atomic<unsigned long long>& indexed,
                   std::shared_ptr<DirectoryTracker> tracker,
                   bool recursive = true,
                   const std::unordered_map<std::wstring, const AppEntry*>* previous = nullptr,
                   std::atomic<unsigned long long>* newApps = nullptr,
                   std::atomic<unsigned long long>* changedApps = nullptr,
                   std::atomic<unsigned long long>* unchangedApps = nullptr,
                   const std::atomic<bool>* cancel = nullptr) {
    // Stack manual: recursive_directory_iterator can stop when it hits an inaccessible folder.
    std::vector<fs::path> pending;
    pending.push_back(directory);

    bool complete = true;
    // Thread-local counters, flushed to the shared atomics once per call.
    unsigned long long localIndexed = 0;
    unsigned long long localNew = 0;
    unsigned long long localChanged = 0;
    unsigned long long localUnchanged = 0;
    auto flushCounters = [&]() {
        if (localIndexed) indexed.fetch_add(localIndexed, std::memory_order_relaxed);
        if (localNew && newApps) newApps->fetch_add(localNew, std::memory_order_relaxed);
        if (localChanged && changedApps) changedApps->fetch_add(localChanged, std::memory_order_relaxed);
        if (localUnchanged && unchangedApps) unchangedApps->fetch_add(localUnchanged, std::memory_order_relaxed);
        localIndexed = localNew = localChanged = localUnchanged = 0;
    };

    while (!pending.empty() && !stopped) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            stopped = true;
            break;
        }
        const fs::path current = pending.back();
        pending.pop_back();

        if (!tracker->mark(current)) continue;

        std::error_code error;
        fs::directory_iterator it(current, fs::directory_options::skip_permission_denied, error);
        if (error) {
            if (isPermissionError(error)) continue;
            complete = false;
            continue;
        }

        const fs::directory_iterator end;
        while (it != end) {
            const fs::path path = it->path();
            std::error_code typeError;
            const fs::file_status status = it->status(typeError);
            if (!typeError && fs::is_directory(status)) {
                if (recursive && !shouldSkipDirectory(path) && !isReparsePoint(path)) {
                    pending.push_back(path);
                }
            } else if (!typeError && fs::is_regular_file(status)) {
                ++localIndexed;
                const std::wstring pathString = path.wstring();
                const std::wstring extension = lowerExtension(path);
                if (isExecutableExtension(extension) &&
                    isExecutableFile(path, extension, pathString)) {
                    const FileMeta meta = readFileMeta(path);
                    const AppEntry* oldApp = nullptr;
                    if (previous) {
                        const auto oldIt = previous->find(pathString);
                        if (oldIt != previous->end()) oldApp = oldIt->second;
                    }

                    const bool unchanged = oldApp != nullptr && meta.valid &&
                        oldApp->size == meta.size && oldApp->mtime_utc == meta.mtime_utc;
                    if (unchanged) {
                        ++localUnchanged;
                    } else if (oldApp != nullptr) {
                        ++localChanged;
                    } else {
                        ++localNew;
                    }

                    AppEntry app;
                    app.id = L"disk:" + pathString;
                    app.name = path.stem().wstring();
                    app.target = pathString;
                    app.path = pathString;
                    app.kind = (extension == L".ps1" || extension == L".bat") ? L"script" : L"portable";
                    app.group = L"Detectados";
                    app.size = meta.size;
                    app.mtime_utc = meta.mtime_utc;
                    addApp(apps, seen, std::move(app));

                    if (apps.size() >= 20000) {
                        stopped = true;
                        flushCounters();
                        return false;
                    }
                }
            }

            it.increment(error);
            if (error) {
                error.clear();
                if (!isPermissionError(error)) complete = false;
                break;
            }
        }
    }
    flushCounters();
    return complete && !stopped;
}

std::vector<AppEntry> discoverExecutables(
    std::atomic<unsigned long long>& indexed,
    const std::vector<AppEntry>& previous,
    std::atomic<unsigned long long>& newApps,
    std::atomic<unsigned long long>& changedApps,
    std::atomic<unsigned long long>& unchangedApps,
    bool& complete,
    const std::atomic<bool>* cancel) {
    const DWORD drives = GetLogicalDrives();
    std::vector<fs::path> roots;
    for (DWORD drive = 0; drive < 26; ++drive) {
        if ((drives & (1u << drive)) == 0) continue;

        wchar_t rootBuffer[4] = {static_cast<wchar_t>(L'A' + drive), L':', L'\\', L'\0'};
        const fs::path root(rootBuffer);
        if (GetDriveTypeW(root.c_str()) != DRIVE_FIXED) continue;
        roots.push_back(root);
    }

    struct ScanTask {
        fs::path root;
        bool recursive;
    };
    std::vector<ScanTask> tasks;
    for (const auto& root : roots) {
        tasks.push_back({root, false});
        std::error_code error;
        fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, error);
        if (!error) {
            const fs::directory_iterator end;
            while (it != end) {
                std::error_code typeError;
                if (it->is_directory(typeError) && !shouldSkipDirectory(it->path()) &&
                    !isReparsePoint(it->path())) {
                    tasks.push_back({it->path(), true});
                }
                it.increment(error);
                if (error) {
                    error.clear();
                    break;
                }
            }
        }
    }

    const auto tracker = std::make_shared<DirectoryTracker>();
        if (tasks.empty()) {
            complete = false;
            return {};
        }
        std::unordered_map<std::wstring, const AppEntry*> previousByPath;
        previousByPath.reserve(previous.size());
        for (const auto& app : previous) previousByPath[app.path] = &app;

        const unsigned hardwareThreads = static_cast<unsigned>(std::thread::hardware_concurrency());
        const unsigned workerCount = static_cast<unsigned>(std::min<size_t>(
            std::max<size_t>(1, std::min<size_t>(hardwareThreads, 8)), std::max<size_t>(1, tasks.size())));
        std::vector<std::vector<AppEntry>> partial(workerCount);
        std::vector<std::thread> workers;
        std::atomic<bool> scanComplete{true};
        std::atomic<size_t> nextTask{0};
        workers.reserve(workerCount);

        for (unsigned worker = 0; worker < workerCount; ++worker) {
            workers.emplace_back([&, worker] {
                try {
                    std::vector<AppEntry> localApps;
                    std::unordered_set<std::wstring> localSeen;
                    bool stopped = false;
                    while (!stopped) {
                        const size_t index = nextTask.fetch_add(1, std::memory_order_relaxed);
                        if (index >= tasks.size()) break;
                        if (!scanDirectory(tasks[index].root, localApps, localSeen, stopped,
                                           indexed, tracker, tasks[index].recursive,
                                           &previousByPath, &newApps, &changedApps,
                                           &unchangedApps, cancel)) {
                            scanComplete.store(false, std::memory_order_relaxed);
                        }
                    }
                    partial[worker] = std::move(localApps);
                } catch (...) {
                    partial[worker].clear();
                    scanComplete.store(false, std::memory_order_relaxed);
                }
            });
        }
        for (auto& thread : workers) thread.join();

        std::vector<AppEntry> apps;
        std::unordered_set<std::wstring> seen;
        for (auto& batch : partial) {
            for (auto& app : batch) addApp(apps, seen, std::move(app));
        }
        complete = scanComplete.load(std::memory_order_relaxed);
        return apps;
    }

std::wstring utf8ToWide(const std::string& text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                          static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                       result.data(), length);
    return result;
}

void loadUwpApps(std::vector<AppEntry>& apps, std::unordered_set<std::wstring>& seen) {
    std::unordered_set<std::wstring> existingNames;
    for (const auto& app : apps) {
        std::wstring name = app.name;
        for (auto& character : name) character = static_cast<wchar_t>(towlower(character));
        existingNames.insert(name);
    }

    // PowerShell (Get-StartApps) is slow (~1s); cache the raw list for 10 min.
    struct UwpEntry { std::wstring displayName; std::wstring appId; };
    static std::vector<UwpEntry> cache;
    static std::chrono::steady_clock::time_point cacheTime{};
    constexpr auto kUwpCacheTTL = std::chrono::minutes(10);
    if (cache.empty() || std::chrono::steady_clock::now() - cacheTime > kUwpCacheTTL) {
        const std::string command =
            "powershell.exe -NoProfile -NonInteractive -Command \""
            "$ErrorActionPreference='SilentlyContinue'; "
            "[Console]::OutputEncoding=[Text.Encoding]::UTF8; "
            "Get-StartApps | Where-Object { $_.AppID -like '*!App' } | "
            "ForEach-Object { $_.Name + [char]9 + $_.AppID }\"";

        FILE* pipe = _popen(command.c_str(), "r");
        if (pipe == nullptr) return;

        std::vector<UwpEntry> parsed;
        auto processLine = [&](std::string line) {
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
            const auto tab = line.find('\t');
            if (tab == std::string::npos) return;
            const std::string nameText = line.substr(0, tab);
            const std::string idText = line.substr(tab + 1);
            if (nameText.empty() || idText.empty()) return;
            const std::wstring displayName = trim(utf8ToWide(nameText));
            const std::wstring appId = trim(utf8ToWide(idText));
            if (displayName.empty() || appId.empty()) return;
            parsed.push_back({displayName, appId});
        };

        std::string line;
        char buffer[4096];
        while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
            line += buffer;
            const auto newline = line.find('\n');
            if (newline != std::string::npos) {
                processLine(line.substr(0, newline));
                line.clear();
            }
        }
        if (!line.empty()) processLine(line);
        _pclose(pipe);

        if (!parsed.empty()) {
            cache = std::move(parsed);
            cacheTime = std::chrono::steady_clock::now();
        }
    }

    for (const auto& entry : cache) {
        std::wstring key = entry.displayName;
        for (auto& character : key) character = static_cast<wchar_t>(towlower(character));
        if (existingNames.count(key) != 0) continue;

        AppEntry app;
        app.id = L"uwp:" + entry.appId;
        app.name = entry.displayName;
        app.target = L"explorer.exe";
        app.command = L"explorer.exe";
        app.args = {L"shell:AppsFolder\\" + entry.appId};
        app.kind = L"store";
        app.group = L"Apps de Windows";
        app.publisher = L"Microsoft Store";
        addApp(apps, seen, std::move(app));
    }
}

std::vector<AppEntry> discoverApps() {
    std::vector<AppEntry> apps;
    std::unordered_set<std::wstring> seen;

    const auto appData = std::getenv("APPDATA");
    const auto programData = std::getenv("ProgramData");
    if (appData != nullptr) {
        scanStartMenu(fs::path(appData) / L"Microsoft" / L"Windows" / L"Start Menu" / L"Programs", apps, seen);
    }
    if (programData != nullptr) {
        scanStartMenu(fs::path(programData) / L"Microsoft" / L"Windows" / L"Start Menu" / L"Programs", apps, seen);
    }

    collectRegistryKey(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", apps, seen);
    collectRegistryKey(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall", apps, seen);
    collectRegistryKey(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", apps, seen);

    loadConfig(apps, seen);
    loadUwpApps(apps, seen);
    return apps;
}

bool scanTestRoot(const fs::path& root,
                  std::vector<AppEntry>& apps,
                  const std::vector<AppEntry>& previous,
                  std::atomic<unsigned long long>& indexed,
                  std::atomic<unsigned long long>& newApps,
                  std::atomic<unsigned long long>& changedApps,
                  std::atomic<unsigned long long>& unchangedApps,
                  const std::atomic<bool>* cancel) {
    std::unordered_map<std::wstring, const AppEntry*> previousByPath;
    previousByPath.reserve(previous.size());
    for (const auto& app : previous) previousByPath[app.path] = &app;

    std::unordered_set<std::wstring> seen;
    bool stopped = false;
    return scanDirectory(root, apps, seen, stopped, indexed,
                         std::make_shared<DirectoryTracker>(), true,
                         &previousByPath, &newApps, &changedApps, &unchangedApps,
                         cancel);
}
