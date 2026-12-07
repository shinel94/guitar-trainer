#pragma once

#include "AppState.h"

#include <string>

class ConfigManager {
public:
    static bool load(AppSettings& settings, const std::string& path = "config.json");
    static bool save(const AppSettings& settings, const std::string& path = "config.json");
};
