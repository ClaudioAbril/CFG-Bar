#pragma once

#include "apps.h"

#include <string>
#include <vector>

// Precomputes the normalized search fields (name + haystack) for an app once,
// so searchApps() no longer re-normalizes them on every keystroke.
void prepareSearchIndex(AppEntry& app);

std::vector<const AppEntry*> searchApps(const std::wstring& query, const std::vector<AppEntry>& apps);

// Searches two source vectors in one pass and ranks all matches together.
std::vector<const AppEntry*> searchAppsCombined(const std::wstring& query,
                                                const std::vector<AppEntry>& primary,
                                                const std::vector<AppEntry>& secondary);
