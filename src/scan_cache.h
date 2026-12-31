#pragma once

#include <ctime>
#include <filesystem>
#include <vector>

#include "apps.h"

constexpr std::size_t kDiskCacheTTLSeconds = 12 * 60 * 60;

bool loadDiskCache(const std::filesystem::path& dbPath,
                   std::vector<AppEntry>& apps,
                   std::time_t& scanTime);

bool saveDiskCache(const std::filesystem::path& dbPath,
                   const std::vector<AppEntry>& apps);