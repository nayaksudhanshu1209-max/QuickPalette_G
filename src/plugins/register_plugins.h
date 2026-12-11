#pragma once
#include <vector>
#include <memory>
#include "../core/plugin_api.h"

// Include each feature folder here:
#include "apps/apps_plugin.h"
#include "files/files_plugin.h"
#include "bangs/bangs_plugin.h"
#include "calculator/calc_plugin.h"
#include "win_settings/settings_search_plugin.h"
#include "commands/commands_plugin.h"
#include "settings_gui/settings_gui_plugin.h"
#include "power_plans/power_plans_plugin.h"
#include "quick_answer/quick_answer_plugin.h"
#include "clipboard/clipboard_plugin.h"

inline void registerAllPlugins(std::vector<std::unique_ptr<IPlugin>>& registry) {
    registry.reserve(10);
    registry.push_back(std::make_unique<CalcPlugin>());
    registry.push_back(std::make_unique<AppsPlugin>());
    registry.push_back(std::make_unique<FilesPlugin>());
    registry.push_back(std::make_unique<WinSettingsPlugin>());
    registry.push_back(std::make_unique<PowerPlansPlugin>());
    registry.push_back(std::make_unique<CommandsPlugin>());
    registry.push_back(std::make_unique<SettingsGuiPlugin>());
    registry.push_back(std::make_unique<BangsPlugin>());
    registry.push_back(std::make_unique<QuickAnswerPlugin>());
    registry.push_back(std::make_unique<ClipboardPlugin>());
}
