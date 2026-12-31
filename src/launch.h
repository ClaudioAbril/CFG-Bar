#pragma once

#include "apps.h"

#include <string>

struct LaunchResult {
    bool ok = false;
    std::wstring error;
    std::wstring mode;
};

LaunchResult launchApp(const AppEntry& app, bool admin);
