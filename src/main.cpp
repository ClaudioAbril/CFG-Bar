#include <windows.h>
#include <dwmapi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dxgi1_2.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <winternl.h>

#include <atomic>
#include <algorithm>
#include <chrono>
#include <cwchar>
#include <exception>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "apps.h"
#include "calculator.h"
#include "launch.h"
#include "search.h"
#include "scan_cache.h"

namespace fs = std::filesystem;

const wchar_t kWindowClass[] = L"CFGBarWindow";
wchar_t kBuild[] = L"2027-01-01.37";

namespace {

constexpr int kRowHeight = 40;
constexpr int kResultsTop = 76;
constexpr int kFooterHeight = 46;
constexpr int kSearchOnlyHeight = 96;
constexpr int kMaxRows = 12;
constexpr int kMaxBlur = 40;
constexpr int kBlurControlWidth = 300;
constexpr int kBlurControlHeight = 48;
constexpr int kHelpMinHeight = 386; // kResultsTop + 310: panel below the search box

#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif
#ifndef DWMSBT_TRANSIENTWINDOW
#define DWMSBT_TRANSIENTWINDOW 3
#endif
#ifndef DWMWA_USE_HOSTBACKDROPBRUSH
#define DWMWA_USE_HOSTBACKDROPBRUSH 17
#endif
constexpr int kToggleHotkey = 1;
constexpr int kQuitHotkey = 2;
constexpr int kHideTimer = 3;
constexpr int kToggleHotkeyFallback = 4;
constexpr int kToggleHotkeyFallback2 = 5;

HWND g_hwnd = nullptr;
HBRUSH g_bgBrush = nullptr;
ID2D1Factory* g_factory = nullptr;
ID2D1HwndRenderTarget* g_rt = nullptr;
IDWriteFactory* g_dwrite = nullptr;

IDWriteTextFormat* g_searchFormat = nullptr;
IDWriteTextFormat* g_textFormat = nullptr;
IDWriteTextFormat* g_smallFormat = nullptr;
IDWriteTextFormat* g_smallRightFormat = nullptr;
IDWriteTextFormat* g_pathFormat = nullptr;

ID2D1SolidColorBrush* g_searchBrush = nullptr;
ID2D1SolidColorBrush* g_selectedBrush = nullptr;
ID2D1SolidColorBrush* g_accentBrush = nullptr;
ID2D1SolidColorBrush* g_textBrush = nullptr;
ID2D1SolidColorBrush* g_mutedBrush = nullptr;
ID2D1SolidColorBrush* g_badgeBrush = nullptr;
ID2D1SolidColorBrush* g_borderBrush = nullptr;
ID2D1SolidColorBrush* g_d2dBgBrush = nullptr;
ID2D1SolidColorBrush* g_helpBrush = nullptr;
bool g_helpOpen = false;
bool gHelpOpacityDragging = false;

std::vector<AppEntry> g_apps;
std::vector<const AppEntry*> g_results;
std::wstring g_query;
size_t g_selected = 0;
int g_hover = -1;
bool g_autostart = false;
std::wstring g_status;
bool g_scanSummaryActive = false;
std::vector<std::wstring> g_scanSummaryLines;
bool g_searchFocus = false;
int g_windowX = 0;
int g_windowY = 0;
bool g_windowPositionValid = false;
bool g_positionDirty = false;

bool g_shouldQuit = false;
bool g_useAcrylic = false;
int g_blurRadius = 20;
bool gOpacityDragging = false;

bool supportsSystemBackdrop();
void applyWindowBackdrop(HWND, bool);

constexpr UINT kScanDoneMessage = WM_APP + 1;
constexpr UINT kScanErrorMessage = WM_APP + 2;
constexpr UINT kScanTimer = WM_APP + 3;
constexpr UINT kSavePositionTimer = WM_APP + 4;
std::vector<AppEntry> g_diskApps;
std::atomic<bool> g_scanRunning{false};
std::atomic<bool> g_scanCancel{false};
std::atomic<unsigned long long> g_indexedCount{0};
std::atomic<unsigned long long> g_newApps{0};
std::atomic<unsigned long long> g_changedApps{0};
std::atomic<unsigned long long> g_unchangedApps{0};

bool g_calculator = false;
double g_calculatorValue = 0.0;
std::wstring g_calculatorError;

std::wstring trim(const std::wstring& value) {
    const std::wstring ws = L" \t\r\n";
    const auto first = value.find_first_not_of(ws);
    if (first == std::wstring::npos) return L"";
    const auto last = value.find_last_not_of(ws);
    return value.substr(first, last - first + 1);
}

std::wstring widen(const char* text) {
    if (text == nullptr) return L"";
    const int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    if (length <= 0) return L"";
    std::wstring result(static_cast<size_t>(length - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text, -1, result.data(), length);
    return result;
}

fs::path blurConfigPath() {
    wchar_t modulePath[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
    if (length == 0) return fs::path(L"config") / L"settings.txt";
    return fs::path(modulePath).parent_path() / L"config" / L"settings.txt";
}

int loadBlurRadius() {
    std::wifstream in(blurConfigPath());
    if (!in) return 35;
    std::wstring line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == L'#') continue;
        const auto equals = line.find(L'=');
        if (equals == std::wstring::npos) continue;
        if (line.substr(0, equals) != L"opacidad" &&
        line.substr(0, equals) != L"opacity") continue;
        wchar_t* end = nullptr;
        const long value = std::wcstol(line.c_str() + equals + 1, &end, 10);
        if (end != nullptr && *end == L'\0' && value >= 0 && value <= kMaxBlur) {
            return static_cast<int>(value);
        }
    }
    return 35;
}

void updateSetting(const std::wstring& key, const std::wstring& value) {
    std::vector<std::wstring> lines;
    bool found = false;
    std::wifstream in(blurConfigPath());
    if (in) {
        std::wstring line;
        while (std::getline(in, line)) {
            const auto equals = line.find(L'=');
            if (equals != std::wstring::npos &&
                trim(line.substr(0, equals)) == key) {
                lines.push_back(key + L'=' + value);
                found = true;
            } else {
                lines.push_back(line);
            }
        }
    }
    if (!found) lines.push_back(key + L'=' + value);

    std::wofstream out(blurConfigPath(), std::ios::trunc);
    if (!out) return;
    for (const auto& line : lines) out << line << L'\n';
}

void saveBlurRadius() {
    updateSetting(L"opacidad", std::to_wstring(g_blurRadius));
}

void saveWindowPosition() {
    if (!g_windowPositionValid) return;
    updateSetting(L"window_x", std::to_wstring(g_windowX));
    updateSetting(L"window_y", std::to_wstring(g_windowY));
}

bool loadWindowPosition(int& x, int& y) {
    std::wifstream in(blurConfigPath());
    if (!in) return false;
    bool foundX = false;
    bool foundY = false;
    long rawX = 0;
    long rawY = 0;
    std::wstring line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == L'#') continue;
        const auto equals = line.find(L'=');
        if (equals == std::wstring::npos) continue;
        const auto key = trim(line.substr(0, equals));
        wchar_t* end = nullptr;
        const long value = std::wcstol(line.c_str() + equals + 1, &end, 10);
        if (end == nullptr || *end != L'\0') continue;
        if (key == L"window_x") {
            rawX = value;
            foundX = true;
        } else if (key == L"window_y") {
            rawY = value;
            foundY = true;
        }
    }
    if (!foundX || !foundY) return false;
    x = static_cast<int>(rawX);
    y = static_cast<int>(rawY);
    return true;
}

void diagLog(const std::wstring& message) {
    static bool enabled = std::wstring(GetCommandLineW()).find(L"--diag") != std::wstring::npos;
    if (!enabled) return;

    wchar_t temp[MAX_PATH];
    const DWORD length = GetTempPathW(MAX_PATH, temp);
    if (length == 0) return;

    std::wofstream log((std::wstring(temp) + L"CFG-Bar-diag.txt").c_str(), std::ios::app);
    if (log) log << message << L"\n";
}

void mergeApps(std::vector<AppEntry>& apps, const std::vector<AppEntry>& extra) {
    std::set<std::wstring> ids;
    for (const auto& app : apps) ids.insert(app.id);

    for (const auto& app : extra) {
        if (app.name.empty()) continue;
        if (ids.count(app.id) != 0) continue;
        ids.insert(app.id);
        apps.push_back(app);
    }
}

int maxRowsForScreen() {
    const int available = GetSystemMetrics(SM_CYSCREEN) - kResultsTop - kFooterHeight - 100;
    const int rows = available / kRowHeight;
    return std::max(1, std::min(rows, kMaxRows));
}

int desiredWindowHeight() {
    const std::wstring trimmed = trim(g_query);
    const bool summaryOnly = g_scanSummaryActive && trimmed.empty() && !g_calculator;
    int height = 0;
    if (trimmed.empty() && !g_calculator && !summaryOnly) {
        height = kSearchOnlyHeight;
    } else if (summaryOnly) {
        height = kResultsTop + static_cast<int>(g_scanSummaryLines.size()) * 24 + kFooterHeight + 24;
    } else if (g_calculator) {
        height = kResultsTop + kRowHeight + kFooterHeight + 24;
    } else {
        const int rows = static_cast<int>(std::min<size_t>(g_results.size(), maxRowsForScreen()));
        if (rows == 0) {
            height = kResultsTop + kRowHeight + kFooterHeight + 24;
        } else {
            height = kResultsTop + rows * kRowHeight + kFooterHeight + 24;
        }
    }

    // The help panel is anchored at height - 310; keep the window tall
    // enough for it to fit fully below the search box.
    if (g_helpOpen) height = std::max(height, kHelpMinHeight);

    const int maxHeight = GetSystemMetrics(SM_CYSCREEN) - 80;
    if (height > maxHeight) height = std::max(kSearchOnlyHeight, maxHeight);
    return height;
}

void resizeForContent() {
    if (!g_hwnd) return;
    RECT rc{};
    GetWindowRect(g_hwnd, &rc);
    int width = rc.right - rc.left;
    if (width <= 0) width = 680;
    const int height = desiredWindowHeight();
    diagLog(L"resize desired=" + std::to_wstring(height) + L" actual=" + std::to_wstring(rc.bottom - rc.top) + L" qlen=" + std::to_wstring(trim(g_query).size()));
    int x = rc.left;
    int y = rc.top;
    const int screenBottom = GetSystemMetrics(0) + GetSystemMetrics(SM_CYSCREEN);
    if (y + height > screenBottom) y = std::max(0, screenBottom - height);
    if (y < 0) y = 0;
    // Skip SetWindowPos when nothing changed: it would fire WM_SIZE and
    // force a render-target resize on every keystroke.
    if (height == rc.bottom - rc.top && y == rc.top && x == rc.left) return;
    const BOOL moved = SetWindowPos(g_hwnd, HWND_TOPMOST, x, y, width, height,
                                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    RECT after{};
    GetWindowRect(g_hwnd, &after);
    diagLog(L"resize after=" + std::to_wstring(after.bottom - after.top) +
            L" ok=" + std::to_wstring(moved ? 1 : 0) + L" qlen=" + std::to_wstring(trim(g_query).size()));
}

void refreshResults() {
    const std::wstring trimmed = trim(g_query);
    g_calculator = !trimmed.empty() && trimmed[0] == L'+';

    if (trimmed.empty() && !g_calculator) {
        g_results.clear();
        g_selected = 0;
    } else if (g_calculator) {
        g_results.clear();
        g_selected = 0;
        if (evaluateExpression(trimmed, g_calculatorValue, g_calculatorError)) {
            g_calculatorError.clear();
        }
    } else {
        g_calculatorError.clear();
        auto t0 = std::chrono::steady_clock::now();
        g_results = searchApps(g_query, g_apps);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
        diagLog(L"searchApps ms=" + std::to_wstring(ms) +
                L" results=" + std::to_wstring(g_results.size()));
        if (trimmed.find(L"whatsapp") != std::wstring::npos) {
            for (const auto* app : g_results) {
                diagLog(L"result name=" + app->name + L" target=" + app->target +
                        L" kind=" + app->kind);
            }
        }
        if (g_results.empty()) g_selected = 0;
        else g_selected = g_selected >= g_results.size() ? 0 : g_selected;
    }

    if (IsWindowVisible(g_hwnd) && !IsIconic(g_hwnd)) resizeForContent();
    diagLog(L"refresh qlen=" + std::to_wstring(trimmed.size()) +
            L" results=" + std::to_wstring(g_results.size()) +
            L" vis=" + std::wstring(IsWindowVisible(g_hwnd) ? L"1" : L"0"));
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

void logWindowState(const wchar_t* tag) {
    if (!g_hwnd) return;
    RECT rc{};
    GetWindowRect(g_hwnd, &rc);
    diagLog(std::wstring(tag) +
            L" visible=" + std::wstring(IsWindowVisible(g_hwnd) ? L"1" : L"0") +
            L" iconic=" + std::wstring(IsIconic(g_hwnd) ? L"1" : L"0") +
            L" foreground_self=" + std::wstring(GetForegroundWindow() == g_hwnd ? L"1" : L"0") +
            L" rect=" + std::to_wstring(rc.left) + L"," + std::to_wstring(rc.top) +
            L"," + std::to_wstring(rc.right) + L"," + std::to_wstring(rc.bottom));
}

void showWindow() {
    if (!g_hwnd) return;
    if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);

    RECT rc{};
    GetWindowRect(g_hwnd, &rc);
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (rc.right <= rc.left || rc.bottom <= rc.top ||
            rc.left < vx || rc.top < vy || rc.right > vx + vw || rc.bottom > vy + vh) {
                int width = rc.right - rc.left;
                int height = rc.bottom - rc.top;
                if (width <= 0) width = 680;
                if (height <= 0) height = 580;
                const int x = vx + (vw - width) / 2;
                const int y = vy + (vh - height) / 2;
                SetWindowPos(g_hwnd, HWND_TOPMOST, x, y, width, height, SWP_SHOWWINDOW);
            }

            const int px = 0;
            const int py = 0;
            const int pw = GetSystemMetrics(SM_CXSCREEN);
            const int ph = GetSystemMetrics(SM_CYSCREEN);
            const bool fullyOnPrimary = rc.left >= px && rc.top >= py &&
                                       rc.right <= px + pw && rc.bottom <= py + ph;
            if (!fullyOnPrimary) {
                int width = rc.right - rc.left;
                int height = rc.bottom - rc.top;
                if (width <= 0) width = 680;
                if (height <= 0) height = 580;
                const int x = px + (pw - width) / 2;
                const int y = py + (ph - height) / 2;
                SetWindowPos(g_hwnd, HWND_TOPMOST, x, y, width, height, SWP_SHOWWINDOW);
            }

    ShowWindow(g_hwnd, SW_SHOW);
    SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    BringWindowToTop(g_hwnd);
    RedrawWindow(g_hwnd, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    SetForegroundWindow(g_hwnd);
    SetFocus(g_hwnd);
    InvalidateRect(g_hwnd, nullptr, TRUE);
    UpdateWindow(g_hwnd);
    resizeForContent();
    applyWindowBackdrop(g_hwnd, g_useAcrylic);
    logWindowState(L"showWindow after");
}

void hideWindow() {
    if (g_hwnd) ShowWindow(g_hwnd, SW_HIDE);
}

bool focusExistingInstance() {
    HWND existing = FindWindowW(kWindowClass, L"CFG-Bar");
    if (!existing) return false;

    const auto build = reinterpret_cast<const wchar_t*>(GetPropW(existing, L"CFGBarBuild"));
    if (build == nullptr || wcscmp(build, kBuild) != 0) {
        MessageBoxW(existing,
                    L"Hay una instancia anterior de CFG-Bar.\r\n\r\n"
                    L"Cerrala con Ctrl+Alt+Q y volvé a abrir la nueva.",
                    L"CFG-Bar", MB_OK | MB_ICONWARNING);
        return false;
    }

    ShowWindow(existing, SW_SHOW);
    SetWindowPos(existing, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    BringWindowToTop(existing);
    AllowSetForegroundWindow(GetCurrentProcessId());
    SetForegroundWindow(existing);
    SetFocus(existing);
    resizeForContent();
    return true;
}

void toggleWindow() {
    if (!g_hwnd) return;
    if (IsWindowVisible(g_hwnd)) hideWindow();
    else showWindow();
}

bool readAutostart() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                     0, KEY_READ, &key) != ERROR_SUCCESS) {
        return false;
    }
    std::wstring value;
    DWORD type = 0;
    DWORD size = 0;
    bool found = RegQueryValueExW(key, L"CFG-Bar", nullptr, &type, nullptr, &size) == ERROR_SUCCESS;
    if (found && size > 0) {
        std::wstring buffer(size / sizeof(wchar_t) + 1, L'\0');
        found = RegQueryValueExW(key, L"CFG-Bar", nullptr, &type,
                                reinterpret_cast<LPBYTE>(buffer.data()), &size) == ERROR_SUCCESS;
        if (found) value.assign(buffer.data(), size / sizeof(wchar_t));
        if (!value.empty() && value.back() == L'\0') value.pop_back();
    }
    RegCloseKey(key);
    return found && !value.empty();
}

bool writeAutostart(bool enabled) {
    wchar_t modulePath[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
    if (length == 0) return false;

    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                        0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return false;
    }

    bool ok = true;
    if (enabled) {
        std::wstring value = L"\"";
        value += modulePath;
        value += L"\" --hidden";
        ok = RegSetValueExW(key, L"CFG-Bar", 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(value.c_str()),
                           static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    } else {
        ok = RegDeleteValueW(key, L"CFG-Bar") == ERROR_SUCCESS || RegGetValueW(
            key, L"CFG-Bar", nullptr, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_FILE_NOT_FOUND;
    }
    RegCloseKey(key);
    return ok;
}

void updateStatus(const std::wstring& message) {
    g_status = message;
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

void launchSelected(bool admin) {
    if (g_calculator) {
        diagLog(L"calc enter qlen=" + std::to_wstring(trim(g_query).size()) +
                L" value=" + std::to_wstring(g_calculatorValue) +
                L" error=" + g_calculatorError);
        if (!g_calculatorError.empty()) {
            updateStatus(L"Error: " + g_calculatorError);
            return;
        }

        if (OpenClipboard(g_hwnd)) {
            diagLog(L"calc clipboard open=1");
            EmptyClipboard();
            const std::wstring text = formatCalculatorResult(g_calculatorValue);
            const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
            HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (handle != nullptr) {
                auto* destination = static_cast<wchar_t*>(GlobalLock(handle));
                if (destination != nullptr) {
                    for (size_t index = 0; index < text.size(); ++index) destination[index] = text[index];
                    destination[text.size()] = L'\0';
                    GlobalUnlock(handle);
                    if (SetClipboardData(CF_UNICODETEXT, handle) != nullptr) {
                        diagLog(L"calc clipboard set=1");
                        CloseClipboard();
                        updateStatus(L"Copiado: " + text);
                        return;
                    }
                }
                GlobalFree(handle);
            }
            CloseClipboard();
        }
        updateStatus(L"No se pudo copiar el resultado.");
        diagLog(L"calc clipboard open=0 set=0");
        return;
    }

    if (g_selected >= g_results.size()) return;
    const AppEntry& app = *g_results[g_selected];
    const LaunchResult result = launchApp(app, admin);
    if (result.ok) {
        updateStatus(admin ? L"Abriendo " + app.name + L" como administrador…"
                           : L"Abriendo " + app.name + L"…");
        SetTimer(g_hwnd, kHideTimer, 250, nullptr);
    } else {
        updateStatus(L"Error: " + result.error);
    }
}

void toggleAutostart() {
    const bool current = readAutostart();
    if (writeAutostart(!current)) {
        g_autostart = !current;
    } else {
        g_autostart = current;
    }
    updateStatus(g_autostart ? L"Autoinicio activado."
                            : L"Autoinicio desactivado.");
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

void applyBlurRadius(HWND hwnd);

void setBlurRadius(int value) {
    value = std::clamp(value, 0, kMaxBlur);
    if (value == g_blurRadius) return;
    g_blurRadius = value;
    saveBlurRadius();
    applyBlurRadius(g_hwnd);
    updateStatus(L"Opacidad: " + std::to_wstring(g_blurRadius));
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

void adjustBlur(int delta) {
    setBlurRadius(g_blurRadius + delta);
}

void rebuildApps() {
    auto t0 = std::chrono::steady_clock::now();
    g_apps = discoverApps();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
    diagLog(L"discoverApps ms=" + std::to_wstring(ms));
    mergeApps(g_apps, g_diskApps);
    for (auto& app : g_apps) prepareSearchIndex(app);
    for (auto& app : g_diskApps) prepareSearchIndex(app);
    refreshResults();
}

fs::path diskCachePath() {
    return fs::path(blurConfigPath()).parent_path() / L"disk_scan.sqlite";
}

void startDiskScan() {
    if (g_scanRunning.load()) {
        updateStatus(L"Ya escaneando ejecutables…");
        return;
    }

    g_scanCancel.store(false);
    g_scanRunning.store(true);
    g_scanSummaryActive = false;
    g_scanSummaryLines.clear();
    g_indexedCount.store(0);
    g_newApps.store(0);
    g_changedApps.store(0);
    g_unchangedApps.store(0);
    SetTimer(g_hwnd, kScanTimer, 120, nullptr);
    updateStatus(L"Buscando ejecutables…");

    std::thread([&] {
        diagLog(L"scan start");
        try {
            bool complete = false;
            auto results = discoverExecutables(g_indexedCount, g_diskApps, g_newApps,
                                              g_changedApps, g_unchangedApps, complete, &g_scanCancel);
            diagLog(L"scan done apps=" + std::to_wstring(results.size()) +
                    L" complete=" + (complete ? L"1" : L"0") +
                    L" new=" + std::to_wstring(g_newApps.load()) +
                    L" changed=" + std::to_wstring(g_changedApps.load()) +
                    L" unchanged=" + std::to_wstring(g_unchangedApps.load()));
            if (g_scanCancel.load()) {
                g_scanRunning.store(false);
                return;
            }

            if (!complete) {
                if (g_hwnd != nullptr) {
                    auto* owned = new std::wstring(
                        L"El escaneo no terminó completo y la caché se conservó.\n"
                        L"Archivos vistos: " + std::to_wstring(g_indexedCount.load()) + L"\n"
                        L"Nuevos: " + std::to_wstring(g_newApps.load()) +
                        L"\nModificados: " + std::to_wstring(g_changedApps.load()) +
                        L"\nSin cambios: " + std::to_wstring(g_unchangedApps.load()));
                    if (!PostMessageW(g_hwnd, kScanErrorMessage, 0, reinterpret_cast<LPARAM>(owned))) {
                        delete owned;
                    }
                }
                g_scanRunning.store(false);
                return;
            }

            if (g_hwnd != nullptr) {
                auto* owned = new std::vector<AppEntry>(std::move(results));
                if (!PostMessageW(g_hwnd, kScanDoneMessage, 0, reinterpret_cast<LPARAM>(owned))) {
                    delete owned;
                }
            }
            g_scanRunning.store(false);
        } catch (const std::exception& error) {
            diagLog(L"scan error: " + widen(error.what()));
            if (g_hwnd != nullptr) {
                auto* owned = new std::wstring(widen(error.what()));
                if (!PostMessageW(g_hwnd, kScanErrorMessage, 0, reinterpret_cast<LPARAM>(owned))) {
                    delete owned;
                }
            }
            g_scanRunning.store(false);
        } catch (...) {
            if (g_hwnd != nullptr) {
                auto* owned = new std::wstring(L"Error desconocido durante el escaneo.");
                if (!PostMessageW(g_hwnd, kScanErrorMessage, 0, reinterpret_cast<LPARAM>(owned))) {
                    delete owned;
                }
            }
            g_scanRunning.store(false);
        }
    }).detach();
}

void handleScanDone(std::vector<AppEntry>* results) {
    try {
        if (results != nullptr) {
            g_diskApps = std::move(*results);
            delete results;
            KillTimer(g_hwnd, kScanTimer);
            auto t0 = std::chrono::steady_clock::now();
            const bool saved = saveDiskCache(diskCachePath(), g_diskApps);
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - t0)
                                .count();
            diagLog(L"saveDiskCache ms=" + std::to_wstring(ms) +
                    L" ok=" + std::to_wstring(saved ? 1 : 0));
            if (!saved) {
                diagLog(L"scan cache save failed");
            }
            rebuildApps();
            g_scanSummaryActive = true;
            g_scanSummaryLines = {
                L"Indexación completada",
                L"",
                L"Archivos vistos: " + std::to_wstring(g_indexedCount.load()),
                L"Nuevos: " + std::to_wstring(g_newApps.load()),
                L"Modificados: " + std::to_wstring(g_changedApps.load()),
                L"Sin cambios: " + std::to_wstring(g_unchangedApps.load()),
                L"Ejecutables: " + std::to_wstring(g_diskApps.size()),
                L"Aplicaciones: " + std::to_wstring(g_apps.size())
            };
            updateStatus(L"");
            diagLog(L"scan applied apps=" + std::to_wstring(g_apps.size()) +
                    L" disk=" + std::to_wstring(g_diskApps.size()));
            refreshResults();
        }
        g_scanRunning.store(false);
    } catch (const std::exception& error) {
        updateStatus(L"Error al procesar el escaneo: " + widen(error.what()));
        g_scanRunning.store(false);
    } catch (...) {
        updateStatus(L"Error desconocido al procesar el escaneo.");
        g_scanRunning.store(false);
    }
}

void reloadApps(bool forceScan = false) {
    if (g_scanRunning.load()) {
        updateStatus(L"Ya escaneando ejecutables…");
        return;
    }

    if (forceScan) {
        rebuildApps();
        updateStatus(L"Cargando ejecutables…");
        startDiskScan();
        return;
    }

    std::vector<AppEntry> cached;
    std::time_t scanTime = 0;
    const bool cacheLoaded = loadDiskCache(diskCachePath(), cached, scanTime);
    diagLog(L"disk cache path=" + diskCachePath().wstring() +
            L" loaded=" + (cacheLoaded ? L"1" : L"0") +
            L" scanTime=" + std::to_wstring(scanTime));
    if (cacheLoaded) {
        g_diskApps = std::move(cached);
        rebuildApps();
        updateStatus(L"Aplicaciones: " + std::to_wstring(g_apps.size()) +
                     L" (" + std::to_wstring(g_diskApps.size()) +
                     L" ejecutables, caché)");
        return;
    }

    rebuildApps();
    updateStatus(L"Cargando ejecutables…");
    startDiskScan();
}

HRESULT createTextFormat(IDWriteFactory* factory, float size, IDWriteTextFormat** out) {
    return factory->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
                                    DWRITE_FONT_WEIGHT_NORMAL,
                                    DWRITE_FONT_STYLE_NORMAL,
                                    DWRITE_FONT_STRETCH_NORMAL,
                                    size, L"es-ES", out);
}

void createTextFormats() {
    if (g_dwrite == nullptr) return;
    createTextFormat(g_dwrite, 22.0f, &g_searchFormat);
    createTextFormat(g_dwrite, 15.0f, &g_textFormat);
    createTextFormat(g_dwrite, 11.0f, &g_smallFormat);
    createTextFormat(g_dwrite, 11.0f, &g_smallRightFormat);
    createTextFormat(g_dwrite, 11.0f, &g_pathFormat);
    if (g_searchFormat) g_searchFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    if (g_textFormat) g_textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    if (g_smallFormat) g_smallFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    if (g_smallRightFormat) g_smallRightFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void ensureBrushes() {
    if (g_rt == nullptr) return;
    auto make = [&](ID2D1SolidColorBrush** out, D2D1::ColorF color) {
        if (*out == nullptr) g_rt->CreateSolidColorBrush(color, out);
    };
    make(&g_searchBrush, D2D1::ColorF(0.10f, 0.12f, 0.17f, 0.0f));
    make(&g_selectedBrush, D2D1::ColorF(0.35f, 0.62f, 1.0f, 0.30f));
    make(&g_accentBrush, D2D1::ColorF(0.42f, 0.72f, 1.0f, 1.0f));
    make(&g_textBrush, D2D1::ColorF(0.93f, 0.95f, 0.98f, 1.0f));
    make(&g_mutedBrush, D2D1::ColorF(0.62f, 0.68f, 0.76f, 1.0f));
    make(&g_badgeBrush, D2D1::ColorF(0.35f, 0.62f, 1.0f, 0.22f));
    make(&g_borderBrush, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.18f));
    make(&g_d2dBgBrush, D2D1::ColorF(0.055f, 0.075f, 0.12f, 0.0f));
    make(&g_helpBrush, D2D1::ColorF(0.045f, 0.06f, 0.10f, 0.94f));
}

void drawText(ID2D1HwndRenderTarget* rt, IDWriteTextFormat* format,
              const std::wstring& text, const D2D1_RECT_F& rect,
              ID2D1SolidColorBrush* color) {
    if (format == nullptr || color == nullptr) return;
    rt->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, &rect,
                  static_cast<ID2D1Brush*>(color), D2D1_DRAW_TEXT_OPTIONS_NONE,
                  DWRITE_MEASURING_MODE_NATURAL);
}

void fillRounded(ID2D1HwndRenderTarget* rt, float x, float y, float w, float h,
                 float radius, ID2D1SolidColorBrush* brush) {
    if (brush == nullptr) return;
    D2D1_RECT_F rect{x, y, x + w, y + h};
    const D2D1_ROUNDED_RECT rounded{rect, radius, radius};
    rt->FillRoundedRectangle(&rounded, brush);
}

bool pointInOpacityControl(int x, int y, int width) {
    return x >= 16 && x <= 304 && y >= 8 && y <= 62;
}

D2D1_RECT_F helpPanelRect(float width, float height) {
    D2D1_RECT_F rect{width - 380.0f, height - 310.0f, width - 20.0f, height - 20.0f};
    if (rect.left < 8.0f) rect.left = 8.0f;
    if (rect.top < 8.0f) rect.top = 8.0f;
    if (rect.right > width - 8.0f) rect.right = width - 8.0f;
    if (rect.bottom > height - 8.0f) rect.bottom = height - 8.0f;
    return rect;
}

bool pointInHelpClose(int x, int y, const D2D1_RECT_F& panel) {
    const float left = panel.right - 36.0f;
    const float top = panel.top + 8.0f;
    return x >= left && x <= left + 24.0f && y >= top && y <= top + 24.0f;
}

bool pointInHelpOpacitySlider(int x, int y, const D2D1_RECT_F& panel) {
    const float left = panel.left + 20.0f;
    const float top = panel.top + 187.0f;
    const float width = 240.0f;
    const float height = 6.0f;
    return x >= left - 4.0f && x <= left + width + 4.0f &&
           y >= top - 4.0f && y <= top + height + 4.0f;
}

bool pointInHelpAutostart(int x, int y, const D2D1_RECT_F& panel) {
    const float left = panel.left + 12.0f;
    const float top = panel.top + 217.0f;
    const float right = panel.right - 12.0f;
    const float bottom = panel.top + 243.0f;
    return x >= left && x <= right && y >= top && y <= bottom;
}

int opacityFromXRange(int x, float trackX, float trackEnd) {
    if (trackEnd <= trackX) return g_blurRadius;
    const float ratio = std::clamp((static_cast<float>(x) - trackX) / (trackEnd - trackX), 0.0f, 1.0f);
    return static_cast<int>(ratio * kMaxBlur + 0.5f);
}

void drawOpacityControl(int width) {
    const float labelX = 18.0f;
    const float labelY = 12.0f;
    const float labelW = 110.0f;
    const float trackX = 20.0f;
    const float trackY = 38.0f;
    const float trackW = 280.0f;
    const float trackH = 6.0f;
    const float valueX = static_cast<float>(width) - 100.0f;
    const float valueW = 80.0f;
    const float progress = static_cast<float>(g_blurRadius) / static_cast<float>(kMaxBlur);

    drawText(g_rt, g_smallFormat, L"Opacidad",
             D2D1_RECT_F{labelX, labelY, labelX + labelW, labelY + 26.0f},
             g_mutedBrush);
    g_rt->FillRectangle(D2D1::RectF(trackX, trackY, trackX + trackW, trackY + trackH),
                        g_borderBrush);
    g_rt->FillRectangle(D2D1::RectF(trackX, trackY, trackX + trackW * progress, trackY + trackH),
                        g_selectedBrush);
    const float knobX = trackX + trackW * progress;
    g_rt->FillEllipse(D2D1_ELLIPSE{knobX, trackY + trackH / 2.0f, 5.0f, 5.0f}, g_accentBrush);
    drawText(g_rt, g_smallRightFormat, std::to_wstring(g_blurRadius),
             D2D1_RECT_F{valueX, labelY, valueX + valueW, labelY + 26.0f},
             g_accentBrush);
}

void applyBlurRadius(HWND hwnd) {
    if (!hwnd) return;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!(ex & WS_EX_LAYERED)) {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
    }
    if (g_blurRadius == 0) {
        SetLayeredWindowAttributes(hwnd, RGB(0, 0, 0), 255, LWA_COLORKEY);
    } else {
        SetLayeredWindowAttributes(hwnd, 0, (g_blurRadius * 255) / kMaxBlur, LWA_ALPHA);
    }
    diagLog(std::wstring(L"opacity=") + std::to_wstring(g_blurRadius));
}

void drawResultRow(const AppEntry* app, int index, float width) {
    const float y = kResultsTop + index * kRowHeight;
    const D2D1_RECT_F rowRect{10.0f, y, width - 10.0f, y + kRowHeight - 7.0f};

    if (static_cast<size_t>(index) == g_selected) {
        fillRounded(g_rt, rowRect.left, rowRect.top, rowRect.right - rowRect.left,
                    rowRect.bottom - rowRect.top, 10.0f, g_selectedBrush);
    } else if (index == g_hover) {
        fillRounded(g_rt, rowRect.left, rowRect.top, rowRect.right - rowRect.left,
                    rowRect.bottom - rowRect.top, 10.0f, g_searchBrush);
    }

    const float iconX = rowRect.left + 10.0f;
    const float iconY = rowRect.top + 6.0f;
    fillRounded(g_rt, iconX, iconY, 28.0f, 28.0f, 8.0f, g_searchBrush);
    const std::wstring initial = app->name.empty() ? L"?" : std::wstring(1, app->name[0]);
    const D2D1_RECT_F initialRect{iconX, iconY - 1.0f, iconX + 28.0f, iconY + 29.0f};
    drawText(g_rt, g_textFormat, initial, initialRect, g_accentBrush);

    const D2D1_RECT_F titleRect{rowRect.left + 48.0f, rowRect.top + 2.0f, rowRect.right - 92.0f, rowRect.top + 20.0f};
    drawText(g_rt, g_textFormat, app->name, titleRect, g_textBrush);
    if (!app->path.empty()) {
        const D2D1_RECT_F pathRect{rowRect.left + 48.0f, rowRect.top + 20.0f,
                                   rowRect.right - 92.0f, rowRect.top + 36.0f};
        drawText(g_rt, g_pathFormat, app->path, pathRect, g_mutedBrush);
    }

    if (app->admin) {
        const float badgeX = rowRect.right - 72.0f;
        const float badgeY = rowRect.top + 9.0f;
        fillRounded(g_rt, badgeX, badgeY, 62.0f, 20.0f, 10.0f, g_badgeBrush);
        drawText(g_rt, g_smallFormat, L"Admin",
                 D2D1_RECT_F{badgeX + 8.0f, badgeY - 1.0f, badgeX + 62.0f, badgeY + 20.0f},
                 g_accentBrush);
    }
}

void drawUI() {
    if (g_rt == nullptr) return;

    D2D1_SIZE_F size = g_rt->GetSize();
    const FLOAT width = size.width;
    const FLOAT height = size.height;
    const bool showResultsArea = !trim(g_query).empty() || g_calculator || g_scanSummaryActive;

    g_rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f));

    D2D1_RECT_F backgroundRect{0.0f, 0.0f, width, height};
    const D2D1_ROUNDED_RECT background{backgroundRect, 24.0f, 24.0f};
    if (g_d2dBgBrush != nullptr) {
        const float bgAlpha = (g_blurRadius == 0) ? 0.0f : 1.0f;
        g_d2dBgBrush->SetColor(D2D1::ColorF(0.055f, 0.075f, 0.12f, bgAlpha));
        g_rt->FillRectangle(&backgroundRect, g_d2dBgBrush);
    }
    if (g_borderBrush != nullptr) g_rt->DrawRoundedRectangle(&background, g_borderBrush);

    const D2D1_RECT_F accent{0.0f, 0.0f, width, 3.0f};
    g_rt->FillRectangle(&accent, g_accentBrush);

    const D2D1_ROUNDED_RECT searchRect{D2D1_RECT_F{18.0f, 14.0f, width - 18.0f, 64.0f}, 14.0f, 14.0f};
    g_rt->FillRoundedRectangle(&searchRect, g_searchBrush);

    const std::wstring placeholder = L"Buscar aplicaciones…";
    const std::wstring& text = g_query.empty() ? placeholder : g_query;
    const D2D1_RECT_F textRect{70.0f, 16.0f, width - 20.0f, 54.0f};
    drawText(g_rt, g_searchFormat, text, textRect, g_query.empty() ? g_mutedBrush : g_textBrush);

    if (g_searchFocus) {
        const std::wstring& caretText = g_query.empty() ? placeholder : g_query;
        IDWriteTextLayout* layout = nullptr;
        if (caretText.size() > 0 &&
            g_dwrite->CreateTextLayout(caretText.data(), static_cast<UINT32>(caretText.size()),
                                      g_searchFormat, 10000.0f, 10000.0f,
                                      &layout) == S_OK && layout != nullptr) {
            DWRITE_TEXT_METRICS metrics{};
            layout->GetMetrics(&metrics);
            float caretX = 70.0f + metrics.width;
            if (caretX > width - 24.0f) caretX = width - 24.0f;
            g_rt->FillRectangle(D2D1::RectF(caretX, 20.0f, caretX + 2.0f, 50.0f),
                                g_accentBrush);
            layout->Release();
        }
    }

    if (g_calculator) {
        const D2D1_RECT_F rowRect{10.0f, kResultsTop, width - 10.0f, kResultsTop + kRowHeight - 7.0f};
        fillRounded(g_rt, rowRect.left, rowRect.top, rowRect.right - rowRect.left,
                    rowRect.bottom - rowRect.top, 10.0f, g_selectedBrush);

        const float iconX = rowRect.left + 10.0f;
        const float iconY = rowRect.top + 6.0f;
        fillRounded(g_rt, iconX, iconY, 28.0f, 28.0f, 8.0f, g_searchBrush);
        drawText(g_rt, g_textFormat, L"=",
                 D2D1_RECT_F{iconX, iconY - 1.0f, iconX + 28.0f, iconY + 29.0f}, g_accentBrush);

        const std::wstring title = g_calculatorError.empty()
                                      ? L"= " + formatCalculatorResult(g_calculatorValue)
                                      : L"Error";
        const D2D1_RECT_F titleRect{rowRect.left + 48.0f, rowRect.top + 2.0f,
                                   rowRect.right - 92.0f, rowRect.top + 20.0f};
        drawText(g_rt, g_textFormat, title, titleRect, g_textBrush);

        const std::wstring meta = g_calculatorError.empty()
                                     ? L"Calculadora · Enter: copiar"
                                     : g_calculatorError;
        const D2D1_RECT_F metaRect{rowRect.left + 48.0f, rowRect.top + 20.0f,
                                  rowRect.right - 92.0f, rowRect.top + 36.0f};
        drawText(g_rt, g_smallFormat, meta, metaRect, g_mutedBrush);
    }

    const bool summaryOnly = g_scanSummaryActive && trim(g_query).empty() && !g_calculator;
    if (summaryOnly) {
        float y = kResultsTop + 8.0f;
        for (const auto& line : g_scanSummaryLines) {
            if (!line.empty()) {
                drawText(g_rt, g_textFormat, line,
                         D2D1_RECT_F{24.0f, y, width - 48.0f, y + 22.0f},
                         g_textBrush);
            }
            y += 24.0f;
        }
    } else if (showResultsArea && g_results.empty() && !g_calculator) {
        drawText(g_rt, g_textFormat, L"Sin resultados",
                 D2D1_RECT_F{24.0f, kResultsTop + 8.0f, width - 48.0f, kResultsTop + 42.0f},
                 g_mutedBrush);
    }

    const int maxRows = std::max(1, (static_cast<int>(height) - kResultsTop - kFooterHeight) / kRowHeight);
    const int rowCount = g_calculator ? 0 : (static_cast<int>(g_results.size()) < maxRows
                                                ? static_cast<int>(g_results.size())
                                                : maxRows);

    for (int index = 0; index < rowCount; ++index) {
        drawResultRow(g_results[static_cast<size_t>(index)], index, width);
    }

    if (showResultsArea) {
        const float footerY = height - kFooterHeight;
        const D2D1_RECT_F line{16.0f, footerY, width - 16.0f, footerY + 1.0f};
        g_rt->FillRectangle(&line, g_mutedBrush);

        std::wstring footerStatus = g_status;
    if (g_scanRunning.load()) {
        footerStatus += L" · " + std::to_wstring(g_indexedCount.load()) + L" archivos";
    }
    drawText(g_rt, g_smallFormat, footerStatus, D2D1_RECT_F{16.0f, footerY + 8.0f, 420.0f, footerY + 28.0f},
             g_mutedBrush);
    }

    const float iconSize = 22.0f;
    const float iconX = width - 44.0f;
    const float iconY = height - 30.0f;

    if (g_helpOpen) {
        const D2D1_RECT_F panel = helpPanelRect(width, height);
        fillRounded(g_rt, panel.left, panel.top, panel.right - panel.left,
                    panel.bottom - panel.top, 12.0f, g_helpBrush);
        g_rt->DrawRectangle(D2D1::RectF(panel.left, panel.top, panel.right, panel.bottom),
                            g_borderBrush);

        drawText(g_rt, g_textFormat, L"Ayuda",
                 D2D1_RECT_F{panel.left + 14.0f, panel.top + 8.0f, panel.left + 120.0f, panel.top + 30.0f},
                 g_textBrush);

        const D2D1_RECT_F closeRect{panel.right - 36.0f, panel.top + 8.0f, panel.right - 12.0f, panel.top + 32.0f};
        g_rt->DrawRectangle(D2D1::RectF(closeRect.left, closeRect.top, closeRect.right, closeRect.bottom),
                            g_borderBrush);
        drawText(g_rt, g_smallFormat, L"X", closeRect, g_mutedBrush);

        const float lineY = panel.top + 38.0f;
        const float lineH = 17.0f;
        const float textLeft = panel.left + 16.0f;
        const float textRight = panel.right - 16.0f;
        drawText(g_rt, g_smallFormat, L"Opacidad: arrastrá la barra",
                 D2D1_RECT_F{textLeft, lineY, textRight, lineY + lineH}, g_mutedBrush);
        drawText(g_rt, g_smallFormat, L"Ctrl+Alt+←/→: ajustar",
                 D2D1_RECT_F{textLeft, lineY + lineH, textRight, lineY + 2 * lineH}, g_mutedBrush);
        drawText(g_rt, g_smallFormat, L"Ctrl+Alt+0: reset 20",
                 D2D1_RECT_F{textLeft, lineY + 2 * lineH, textRight, lineY + 3 * lineH}, g_mutedBrush);
        drawText(g_rt, g_smallFormat, L"Ctrl+Enter: abrir como administrador",
                 D2D1_RECT_F{textLeft, lineY + 3 * lineH, textRight, lineY + 4 * lineH}, g_mutedBrush);
        drawText(g_rt, g_smallFormat, L"Ctrl+Alt+Q: salir",
                 D2D1_RECT_F{textLeft, lineY + 4 * lineH, textRight, lineY + 5 * lineH}, g_mutedBrush);
        drawText(g_rt, g_smallFormat, L"Arrastrar bordes: mover",
                 D2D1_RECT_F{textLeft, lineY + 5 * lineH, textRight, lineY + 6 * lineH}, g_mutedBrush);
        drawText(g_rt, g_smallFormat, L"+fórmula: calculadora · ej. +(28+4) * 8",
                 D2D1_RECT_F{textLeft, lineY + 6 * lineH, textRight, lineY + 7 * lineH}, g_mutedBrush);

        const float opacityLabelY = panel.top + 167.0f;
        drawText(g_rt, g_textFormat, L"Opacidad",
                 D2D1_RECT_F{textLeft, opacityLabelY, textLeft + 160.0f, opacityLabelY + 22.0f},
                 g_textBrush);
        drawText(g_rt, g_smallFormat, std::to_wstring(g_blurRadius),
                 D2D1_RECT_F{panel.right - 100.0f, opacityLabelY, panel.right - 16.0f,
                             opacityLabelY + 22.0f},
                 g_accentBrush);

        const float trackX = panel.left + 20.0f;
        const float trackY = panel.top + 187.0f;
        const float trackWidth = 240.0f;
        const float trackHeight = 6.0f;
        g_rt->FillRectangle(D2D1::RectF(trackX, trackY, trackX + trackWidth,
                                       trackY + trackHeight),
                            g_searchBrush);
        const float fillWidth = static_cast<float>(g_blurRadius) / kMaxBlur * trackWidth;
        if (fillWidth > 0.0f) {
            g_rt->FillRectangle(D2D1::RectF(trackX, trackY, trackX + fillWidth, trackY + trackHeight),
                                g_accentBrush);
        }
        g_rt->FillEllipse(D2D1_ELLIPSE{static_cast<float>(trackX + fillWidth + 1.0f),
                                              static_cast<float>(trackY + 3.0f),
                                              5.0f, 5.0f},
                          g_accentBrush);

        const float boxX = panel.left + 20.0f;
        const float boxY = panel.top + 222.0f;
        const float boxSize = 18.0f;
        if (g_autostart) {
            g_rt->FillRectangle(D2D1::RectF(boxX, boxY, boxX + boxSize, boxY + boxSize), g_accentBrush);
            g_rt->FillRectangle(D2D1::RectF(boxX + 3.0f, boxY + 8.0f, boxX + 7.0f, boxY + 12.0f), g_textBrush);
            g_rt->FillRectangle(D2D1::RectF(boxX + 7.0f, boxY + 5.0f, boxX + 12.0f, boxY + 9.0f), g_textBrush);
        } else {
            g_rt->DrawRectangle(D2D1::RectF(boxX, boxY, boxX + boxSize, boxY + boxSize), g_mutedBrush);
        }
        drawText(g_rt, g_smallFormat, L"Iniciar con Windows",
                 D2D1_RECT_F{boxX + 28.0f, boxY - 2.0f, panel.right - 20.0f, boxY + 22.0f},
                 g_mutedBrush);

        drawText(g_rt, g_smallFormat, L"Clic fuera para cerrar",
                 D2D1_RECT_F{textLeft, panel.top + 267.0f, textRight, panel.top + 289.0f},
                 g_mutedBrush);
    }

    fillRounded(g_rt, iconX, iconY, iconSize, iconSize, 10.0f, g_helpBrush);
    g_rt->DrawRectangle(D2D1::RectF(iconX, iconY, iconX + iconSize, iconY + iconSize),
                        g_borderBrush);
    drawText(g_rt, g_textFormat, L"?",
             D2D1_RECT_F{iconX - 2.0f, iconY - 4.0f, iconX + iconSize + 2.0f, iconY + iconSize + 4.0f},
             g_textBrush);
}

bool supportsSystemBackdrop() {
    static bool checked = false;
    static bool supported = false;
    if (checked) return supported;
    checked = true;

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return false;
    using RtlGetVersionFn = LONG (WINAPI*)(PRTL_OSVERSIONINFOW);
    auto rtl = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
    if (!rtl) return false;

    RTL_OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof(info);
    if (rtl(&info) != 0) return false;
    supported = info.dwMajorVersion > 10 ||
                (info.dwMajorVersion == 10 && info.dwBuildNumber >= 22621);
    return supported;
}

void applyWindowBackdrop(HWND hwnd, bool acrylic) {
    if (!hwnd) return;

    if (acrylic) {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

        MARGINS margins{-1, -1, -1, -1};
        HRESULT hrExtend = DwmExtendFrameIntoClientArea(hwnd, &margins);

        DWORD backdrop = DWMSBT_TRANSIENTWINDOW;
        HRESULT hrBackdrop = DwmSetWindowAttribute(
            hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));

        diagLog(L"backdrop acrylic extend=" + std::to_wstring(static_cast<LONG>(hrExtend)) +
                L" set=" + std::to_wstring(static_cast<LONG>(hrBackdrop)));
    } else {
        applyBlurRadius(hwnd);
        diagLog(L"backdrop opacity alpha");
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_NCCALCSIZE:
            break;
        case WM_NCHITTEST: {
            POINT screen{LOWORD(lParam), HIWORD(lParam)};
            ScreenToClient(hwnd, &screen);
            RECT client;
            GetClientRect(hwnd, &client);
            if (screen.y >= 0 && screen.y < 12) return HTCAPTION;
            if (screen.x >= 0 && screen.x < 8) return HTCAPTION;
            if (screen.x >= client.right - 8 && screen.x <= client.right) return HTCAPTION;
            break;
        }
        case WM_CREATE: {
            diagLog(L"WM_CREATE");
            g_hwnd = hwnd;
            SetPropW(g_hwnd, L"CFGBarBuild", reinterpret_cast<HANDLE>(kBuild));
            g_bgBrush = CreateSolidBrush(RGB(18, 18, 18));
            applyWindowBackdrop(g_hwnd, g_useAcrylic);
            DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
            DwmSetWindowAttribute(g_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE,
                                 &corner, sizeof(corner));
            g_autostart = readAutostart();
            reloadApps();
            diagLog(L"WM_CREATE resize desired=" + std::to_wstring(desiredWindowHeight()));
            resizeForContent();
            return 0;
        }
        case WM_PAINT: {
            diagLog(L"WM_PAINT");
            PAINTSTRUCT paint;
            HDC hdc = BeginPaint(hwnd, &paint);

            if (g_rt == nullptr) {
                RECT client;
                GetClientRect(hwnd, &client);
                const D2D1_SIZE_U size{static_cast<UINT>(client.right), static_cast<UINT>(client.bottom)};
                D2D1_RENDER_TARGET_PROPERTIES rtProperties{};
                D2D1_PIXEL_FORMAT pixelFormat{};
                pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
                pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
                rtProperties.pixelFormat = pixelFormat;
                D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProperties{};
                hwndProperties.hwnd = hwnd;
                hwndProperties.pixelSize = size;
                hwndProperties.presentOptions = D2D1_PRESENT_OPTIONS_NONE;
                const HRESULT hr = g_factory->CreateHwndRenderTarget(&rtProperties, &hwndProperties, &g_rt);
                diagLog(std::wstring(L"CreateHwndRenderTarget hr=") + std::to_wstring(static_cast<long>(hr)));
                if (FAILED(hr)) g_rt = nullptr;
                ensureBrushes();
            } else {
                RECT client;
                GetClientRect(hwnd, &client);
                const D2D1_SIZE_U current{static_cast<UINT>(client.right), static_cast<UINT>(client.bottom)};
                D2D1_SIZE_U existing = g_rt->GetPixelSize();
                if (existing.width != current.width || existing.height != current.height) {
                    g_rt->Resize(current);
                }
                ensureBrushes();
            }

            if (g_rt == nullptr) {
                RECT client;
                GetClientRect(hwnd, &client);
                FillRect(hdc, &client, g_bgBrush);
                SetTextColor(hdc, RGB(240, 240, 240));
                SetBkMode(hdc, TRANSPARENT);
                DrawTextW(hdc, L"CFG-Bar", -1, &client,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                diagLog(L"fallback paint: D2D unavailable");
                EndPaint(hwnd, &paint);
                return 0;
            }

            if (g_rt != nullptr) {
                g_rt->BeginDraw();
                drawUI();
                const HRESULT drawHr = g_rt->EndDraw();
                diagLog(std::wstring(L"EndDraw hr=") + std::to_wstring(static_cast<long>(drawHr)));
            }
            EndPaint(hwnd, &paint);
            return 0;
        }
        case WM_MOVE: {
            RECT rc{};
            GetWindowRect(hwnd, &rc);
            g_windowX = rc.left;
            g_windowY = rc.top;
            g_windowPositionValid = true;
            g_positionDirty = true;
            SetTimer(hwnd, kSavePositionTimer, 300, nullptr);
            return 0;
        }
        case WM_SIZE: {
            if (g_rt != nullptr && wParam != SIZE_MINIMIZED) {
                g_rt->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
            }
            return 0;
        }
        case WM_ERASEBKGND: {
            RECT client;
            GetClientRect(hwnd, &client);
            FillRect(reinterpret_cast<HDC>(wParam), &client, g_bgBrush);
            return 1;
        }
        case WM_KEYDOWN:
            switch (wParam) {
                case VK_DOWN:
                    if (!g_results.empty()) {
                        g_selected = (g_selected + 1) % g_results.size();
                        InvalidateRect(g_hwnd, nullptr, FALSE);
                    }
                    return 0;
                case VK_LEFT:
                    if ((GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_MENU) & 0x8000)) {
                        adjustBlur(-4);
                        return 0;
                    }
                    break;
                case VK_RIGHT:
                    if ((GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_MENU) & 0x8000)) {
                        adjustBlur(4);
                        return 0;
                    }
                    break;
                case '0':
                    if ((GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_MENU) & 0x8000)) {
                        setBlurRadius(20);
                        return 0;
                    }
                    break;
                case VK_UP:
                    if (!g_results.empty()) {
                        g_selected = (g_selected + g_results.size() - 1) % g_results.size();
                        InvalidateRect(g_hwnd, nullptr, FALSE);
                    }
                    return 0;
                case VK_HOME:
                    g_selected = 0;
                    InvalidateRect(g_hwnd, nullptr, FALSE);
                    return 0;
                case VK_END:
                    if (!g_results.empty()) g_selected = g_results.size() - 1;
                    InvalidateRect(g_hwnd, nullptr, FALSE);
                    return 0;
                case VK_RETURN:
                    launchSelected((GetKeyState(VK_CONTROL) & 0x8000) != 0);
                    return 0;
                case VK_ESCAPE:
                    if (g_helpOpen) {
                        g_helpOpen = false;
                        resizeForContent();
                        InvalidateRect(g_hwnd, nullptr, FALSE);
                        return 0;
                    }
                    hideWindow();
                    return 0;
                case 'R':
                    if (GetKeyState(VK_CONTROL) & 0x8000) {
                        reloadApps(true);
                    }
                    return 0;
                case 'Q':
                    if (GetKeyState(VK_CONTROL) & 0x8000 && (GetKeyState(VK_MENU) & 0x8000)) {
                        g_shouldQuit = true;
                        DestroyWindow(hwnd);
                    }
                    return 0;
                default:
                    return 0;
            }
        case WM_CHAR:
                if (g_scanSummaryActive) {
                    g_scanSummaryActive = false;
                    g_scanSummaryLines.clear();
                }
                if (wParam == VK_BACK) {
                if (!g_query.empty()) {
                    g_query.pop_back();
                    refreshResults();
                }
                return 0;
            }
            if (wParam >= 32 && wParam != 127) {
                g_query += static_cast<wchar_t>(wParam);
                refreshResults();
            }
            return 0;
        case WM_MOUSEMOVE: {
            POINT point{LOWORD(lParam), HIWORD(lParam)};
            RECT client;
            GetClientRect(hwnd, &client);
            if (gHelpOpacityDragging) {
                const D2D1_RECT_F panel = helpPanelRect(client.right, client.bottom);
                setBlurRadius(opacityFromXRange(point.x, panel.left + 20.0f, panel.left + 260.0f));
                return 0;
            }
            const float iconX = client.right - 44.0f;
            const float iconY = client.bottom - 30.0f;
            const float iconSize = 22.0f;
            const bool overHelpIcon = point.x >= iconX - 4.0f && point.x <= iconX + iconSize + 4.0f &&
                                      point.y >= iconY - 4.0f && point.y <= iconY + iconSize + 4.0f;
            if (overHelpIcon && !g_helpOpen) {
                g_helpOpen = true;
                resizeForContent();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            const int maxRows = std::max(1, (static_cast<int>(client.bottom) - kResultsTop - kFooterHeight) / kRowHeight);
            int row = -1;
            if (point.y >= kResultsTop && point.y < kResultsTop + maxRows * kRowHeight) {
                row = (point.y - kResultsTop) / kRowHeight;
                if (row >= static_cast<int>(g_results.size())) row = -1;
            }
            if (row != g_hover) {
                g_hover = row;
                InvalidateRect(g_hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            SetCapture(hwnd);
            POINT point{LOWORD(lParam), HIWORD(lParam)};
            RECT client;
            GetClientRect(hwnd, &client);

            if (g_helpOpen) {
                const D2D1_RECT_F panel = helpPanelRect(client.right, client.bottom);
                if (pointInHelpClose(point.x, point.y, panel)) {
                    g_helpOpen = false;
                    resizeForContent();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (pointInHelpOpacitySlider(point.x, point.y, panel)) {
                    gHelpOpacityDragging = true;
                    setBlurRadius(opacityFromXRange(point.x, panel.left + 20.0f, panel.left + 260.0f));
                    return 0;
                }
                if (pointInHelpAutostart(point.x, point.y, panel)) {
                    toggleAutostart();
                    return 0;
                }
                g_helpOpen = false;
                resizeForContent();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            if (point.y >= 8 && point.y < kResultsTop) {
                        if (g_scanSummaryActive) {
                            g_scanSummaryActive = false;
                            g_scanSummaryLines.clear();
                        }
                        if (!g_query.empty()) {
                            g_query.clear();
                            refreshResults();
                        }
                g_searchFocus = true;
                SetFocus(hwnd);
                return 0;
            }

            const float iconX = client.right - 44.0f;
            const float iconY = client.bottom - 30.0f;
            const float iconSize = 22.0f;
            if (point.x >= iconX - 4.0f && point.x <= iconX + iconSize + 4.0f &&
                point.y >= iconY - 4.0f && point.y <= iconY + iconSize + 4.0f) {
                g_searchFocus = false;
                g_helpOpen = true;
                resizeForContent();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            const int maxRows = std::max(1, (static_cast<int>(client.bottom) - kResultsTop - kFooterHeight) / kRowHeight);
            if (point.y >= kResultsTop && point.y < kResultsTop + maxRows * kRowHeight) {
                const int index = (point.y - kResultsTop) / kRowHeight;
                if (index >= 0 && index < static_cast<int>(g_results.size())) {
                    g_searchFocus = false;
                    g_selected = static_cast<size_t>(index);
                    launchSelected(false);
                }
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (gHelpOpacityDragging) gHelpOpacityDragging = false;
            ReleaseCapture();
            return 0;
        case kScanDoneMessage: {
            auto* results = reinterpret_cast<std::vector<AppEntry>*>(lParam);
            handleScanDone(results);
            return 0;
        }
        case kScanErrorMessage: {
            auto* message = reinterpret_cast<std::wstring*>(lParam);
            if (message != nullptr) {
                updateStatus(L"Error al escanear: " + *message);
                delete message;
            }
            KillTimer(g_hwnd, kScanTimer);
            g_scanRunning.store(false);
            return 0;
        }
        case WM_TIMER: {
            if (wParam == kScanTimer) {
                if (g_scanRunning.load()) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (wParam == kHideTimer) {
                KillTimer(hwnd, kHideTimer);
                hideWindow();
            }
            if (wParam == kSavePositionTimer) {
                KillTimer(hwnd, kSavePositionTimer);
                if (g_positionDirty) {
                    g_positionDirty = false;
                    saveWindowPosition();
                }
            }
            return 0;
        }
        case WM_HOTKEY:
            if (wParam == kToggleHotkey) {
                diagLog(L"WM_HOTKEY alt+space before=" +
                        std::wstring(IsWindowVisible(hwnd) ? L"1" : L"0"));
                toggleWindow();
                diagLog(L"WM_HOTKEY alt+space after=" +
                        std::wstring(IsWindowVisible(hwnd) ? L"1" : L"0"));
            } else if (wParam == kToggleHotkeyFallback) {
                diagLog(L"WM_HOTKEY ctrl+alt+space before=" +
                        std::wstring(IsWindowVisible(hwnd) ? L"1" : L"0"));
                showWindow();
                diagLog(L"WM_HOTKEY ctrl+alt+space after=" +
                        std::wstring(IsWindowVisible(hwnd) ? L"1" : L"0"));
            } else if (wParam == kToggleHotkeyFallback2) {
                diagLog(L"WM_HOTKEY ctrl+alt+shift+space before=" +
                        std::wstring(IsWindowVisible(hwnd) ? L"1" : L"0"));
                showWindow();
                diagLog(L"WM_HOTKEY ctrl+alt+shift+space after=" +
                        std::wstring(IsWindowVisible(hwnd) ? L"1" : L"0"));
            } else if (wParam == kQuitHotkey) {
                diagLog(L"WM_HOTKEY quit");
                g_shouldQuit = true;
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_CLOSE:
            hideWindow();
            return 0;
        case WM_DESTROY:
            diagLog(L"WM_DESTROY");
            if (g_positionDirty) {
                g_positionDirty = false;
                saveWindowPosition();
            }
            if (g_bgBrush != nullptr) {
                DeleteObject(g_bgBrush);
                g_bgBrush = nullptr;
            }
            g_scanCancel.store(true);
            UnregisterHotKey(hwnd, kToggleHotkey);
            UnregisterHotKey(hwnd, kQuitHotkey);
            if (g_rt != nullptr) {
                g_rt->Release();
                g_rt = nullptr;
            }
            if (g_searchFormat) g_searchFormat->Release();
            if (g_textFormat) g_textFormat->Release();
            if (g_smallFormat) g_smallFormat->Release();
    if (g_smallRightFormat) g_smallRightFormat->Release();
    if (g_pathFormat) g_pathFormat->Release();
            if (g_searchBrush) g_searchBrush->Release();
            if (g_selectedBrush) g_selectedBrush->Release();
            if (g_accentBrush) g_accentBrush->Release();
            if (g_textBrush) g_textBrush->Release();
            if (g_mutedBrush) g_mutedBrush->Release();
            if (g_badgeBrush) g_badgeBrush->Release();
            if (g_d2dBgBrush) g_d2dBgBrush->Release();
            if (g_helpBrush) g_helpBrush->Release();
            if (g_dwrite) g_dwrite->Release();
            if (g_factory) g_factory->Release();
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    diagLog(L"start");
    diagLog(std::wstring(L"build ") + kBuild);
    g_blurRadius = loadBlurRadius();
    if (loadWindowPosition(g_windowX, g_windowY)) g_windowPositionValid = true;
    diagLog(L"opacity=" + std::to_wstring(g_blurRadius));
    SetProcessDPIAware();

    HANDLE instanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\CFG-Bar-Test-SingleInstance");
    if (instanceMutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        diagLog(L"duplicate instance");
        HWND existing = nullptr;
        for (int attempt = 0; attempt < 20 && existing == nullptr; ++attempt) {
            existing = FindWindowW(kWindowClass, L"CFG-Bar");
            if (existing == nullptr) Sleep(50);
        }
        if (existing != nullptr) focusExistingInstance();
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    const HRESULT factoryResult = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                                   IID_ID2D1Factory,
                                                   nullptr,
                                                   reinterpret_cast<void**>(&g_factory));
    if (FAILED(factoryResult)) return 1;

    IUnknown* dwriteUnknown = nullptr;
    const HRESULT writeResult = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
                                                   __uuidof(IDWriteFactory),
                                                   &dwriteUnknown);
    if (FAILED(writeResult)) return 1;
    g_dwrite = static_cast<IDWriteFactory*>(dwriteUnknown);

    createTextFormats();

    const wchar_t* className = kWindowClass;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = className;
    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    RegisterClassExW(&wc);

    MONITORINFO monitor{sizeof(MONITORINFO)};
    GetMonitorInfoW(MonitorFromWindow(nullptr, MONITOR_DEFAULTTONEAREST), &monitor);

    const int width = 680;
    const int height = 580;
    int x = monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - width) / 2;
    int y = monitor.rcWork.top + 80;
    if (g_windowPositionValid) {
        x = g_windowX;
        y = g_windowY;
    }

    g_useAcrylic = false;
    DWORD exStyle = WS_EX_TOPMOST;
    DWORD windowStyle = WS_POPUP;
    if (!g_useAcrylic) exStyle |= WS_EX_LAYERED;

    g_hwnd = CreateWindowExW(
        exStyle,
        className, L"CFG-Bar",
        windowStyle,
        x, y, width, height,
        nullptr, nullptr, hInstance, nullptr);
    if (g_hwnd == nullptr) return 1;

    const bool hidden = std::wstring(GetCommandLineW()).find(L"--hidden") != std::wstring::npos;
    if (hidden) {
        ShowWindow(g_hwnd, SW_HIDE);
    } else {
        ShowWindow(g_hwnd, SW_SHOW);
        SetForegroundWindow(g_hwnd);
        SetFocus(g_hwnd);
    }

    const bool altSpace = RegisterHotKey(g_hwnd, kToggleHotkey, MOD_ALT, VK_SPACE);
    const bool ctrlAltSpace = RegisterHotKey(g_hwnd, kToggleHotkeyFallback, MOD_CONTROL | MOD_ALT, VK_SPACE);
    const bool ctrlAltShiftSpace = RegisterHotKey(g_hwnd, kToggleHotkeyFallback2,
                                                 MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_SPACE);
    diagLog(L"hotkeys alt+space=" + std::wstring(altSpace ? L"1" : L"0") +
            L" ctrl+alt+space=" + std::wstring(ctrlAltSpace ? L"1" : L"0") +
            L" ctrl+alt+shift+space=" + std::wstring(ctrlAltShiftSpace ? L"1" : L"0"));
    if (!altSpace && (ctrlAltSpace || ctrlAltShiftSpace)) {
        updateStatus(L"Alt+Space está ocupado. Usá Ctrl+Alt+Space o Ctrl+Alt+Shift+Space.");
    } else if (!altSpace && !ctrlAltSpace && !ctrlAltShiftSpace) {
        MessageBoxW(g_hwnd,
                    L"No se pudo registrar Alt+Space ni los atajos de respaldo.\r\n\r\n"
                    L"Cerrá la otra aplicación que use esa combinación y volvé a abrir CFG-Bar.",
                    L"CFG-Bar", MB_OK | MB_ICONWARNING);
    }

    RegisterHotKey(g_hwnd, kQuitHotkey, MOD_CONTROL | MOD_ALT, 'Q');

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    diagLog(L"message loop ended");
    return 0;
}
