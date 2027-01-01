#pragma once

#include <atomic>
#include <string>
#include <vector>

struct AppEntry {
    std::wstring id;
    std::wstring name;
    std::wstring publisher;
    std::wstring target;
    std::wstring path;
    std::wstring command;
    std::vector<std::wstring> args;
    std::vector<std::wstring> aliases;
    std::wstring group;
    std::wstring kind;
    bool pinned = false;
    bool recent = false;
    bool admin = false;
    bool hidden = false;
    unsigned long long size = 0;
    unsigned long long mtime_utc = 0;
};

std::vector<AppEntry> discoverApps();
std::vector<AppEntry> discoverExecutables(
    std::atomic<unsigned long long>& indexed,
    const std::vector<AppEntry>& previous,
    std::atomic<unsigned long long>& newApps,
    std::atomic<unsigned long long>& changedApps,
    std::atomic<unsigned long long>& unchangedApps,
    bool& complete);
