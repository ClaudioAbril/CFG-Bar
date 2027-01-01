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
};

std::vector<AppEntry> discoverApps();
std::vector<AppEntry> discoverExecutables(std::atomic<unsigned long long>& indexed);
