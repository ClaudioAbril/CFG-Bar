#include "launch.h"

#include <windows.h>
#include <shellapi.h>

#include <filesystem>
#include <string>
#include <vector>

namespace {

std::wstring joinArgs(const std::vector<std::wstring>& args) {
    std::wstring result;
    for (const auto& arg : args) {
        if (!result.empty()) result += L' ';
        if (arg.find_first_of(L" \t\"") == std::wstring::npos) {
            result += arg;
        } else {
            result += L'"';
            for (const wchar_t c : arg) {
                if (c == L'"') result += L'"';
                else result += c;
            }
            result += L'"';
        }
    }
    return result;
}

} // namespace

LaunchResult launchApp(const AppEntry& app, bool admin) {
    LaunchResult result;
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.nShow = SW_SHOWNORMAL;
    info.lpVerb = admin ? L"runas" : L"open";

    std::wstring file;
    std::wstring parameters;
    std::filesystem::path batchDirectory;
    bool useCmd = false;

    if (!app.command.empty()) {
        file = app.command;
        parameters = joinArgs(app.args);
    } else if (!app.target.empty()) {
        file = app.target;
        if (file.size() >= 4 && file.ends_with(L".ps1")) {
            file = L"powershell.exe";
            parameters = L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"";
            parameters += app.target;
            parameters += L"\"";
            if (!app.args.empty()) parameters += L" " + joinArgs(app.args);
        } else {
            parameters = joinArgs(app.args);
        }
    } else {
        result.error = L"El programa no tiene destino.";
        return result;
    }

    if (!admin && file.size() >= 4 && (file.ends_with(L".bat") || file.ends_with(L".cmd"))) {
        batchDirectory = std::filesystem::path(file).parent_path();
        std::wstring commandLine = L"/c \"";
        commandLine += file;
        commandLine += L"\"";
        if (!app.args.empty()) commandLine += L" " + joinArgs(app.args);
        file = L"cmd.exe";
        parameters = commandLine;
        useCmd = true;
    }

    info.lpFile = file.c_str();
    info.lpParameters = parameters.c_str();

    if (useCmd && !batchDirectory.empty()) info.lpDirectory = batchDirectory.c_str();

    if (!ShellExecuteExW(&info)) {
        const DWORD error = GetLastError();
        if (error == 1223) {
            result.error = L"Permiso denegado: cancelaste la confirmación de UAC.";
        } else {
            result.error = L"No se pudo abrir el programa (error " + std::to_wstring(error) + L").";
        }
        return result;
    }

    if (info.hProcess != nullptr) CloseHandle(info.hProcess);
    result.ok = true;
    result.mode = admin ? L"admin" : L"open";
    return result;
}
