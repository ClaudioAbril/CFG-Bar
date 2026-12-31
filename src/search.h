#pragma once

#include "apps.h"

#include <string>
#include <vector>

std::vector<const AppEntry*> searchApps(const std::wstring& query, const std::vector<AppEntry>& apps);
