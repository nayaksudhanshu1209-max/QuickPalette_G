#pragma once
#include <vector>
#include <memory>
#include <type_traits>
#include "../core/plugin_api.h"

// Exact headers matching src/plugins/
#include "quick_answer/quick_answer_plugin.h"
#include "settings_gui/settings_gui_plugin.h"
#include "apps/apps_plugin.h"
#include "bangs/bangs_plugin.h"
#include "calculator/calc_plugin.h"
#include "commands/commands_plugin.h"
#include "files/files_plugin.h"
#include "power_plans/power_plans_plugin.h"
#include "win_settings/settings_search_plugin.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4099)
#endif

// Forward declarations for common class-name aliases (safe even if only one exists)
class AppsPlugin;       class AppPlugin;         class AppLauncherPlugin;
class BangsPlugin;      class WebBangsPlugin;    class WebPlugin;
class CalcPlugin;       class CalculatorPlugin;
class CommandsPlugin;   class CustomCommandsPlugin;
class FilesPlugin;      class FileSearchPlugin;
class PowerPlansPlugin; class PowerPlanPlugin;
class WinSettingsPlugin;

#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace QpRegDetail {
    template <typename T, typename = void>
    struct IsComplete : std::false_type {};

    template <typename T>
    struct IsComplete<T, std::void_t<decltype(sizeof(T))>> : std::true_type {};

    template <typename T>
    inline bool tryPush(std::vector<std::unique_ptr<IPlugin>>& plugins) {
        if constexpr (IsComplete<T>::value) {
            plugins.push_back(std::make_unique<T>());
            return true;
        }
        return false;
    }

    template <typename First, typename... Rest>
    inline void pushFirstComplete(std::vector<std::unique_ptr<IPlugin>>& plugins) {
        if (tryPush<First>(plugins)) return;
        if constexpr (sizeof...(Rest) > 0) {
            pushFirstComplete<Rest...>(plugins);
        }
    }
} // namespace QpRegDetail

inline void registerAllPlugins(std::vector<std::unique_ptr<IPlugin>>& plugins) {
    plugins.clear();

    // 1. NVIDIA AI (Win+C / ? chip) & Settings GUI
    plugins.push_back(std::make_unique<QuickAnswerPlugin>());
    plugins.push_back(std::make_unique<SettingsGuiPlugin>());

    // 2. Installed Apps, Files, Bangs, Calculator, Commands, Power Plans, Windows Settings
    QpRegDetail::pushFirstComplete<AppsPlugin, AppPlugin, AppLauncherPlugin>(plugins);
    QpRegDetail::pushFirstComplete<FilesPlugin, FileSearchPlugin>(plugins);
    QpRegDetail::pushFirstComplete<BangsPlugin, WebBangsPlugin, WebPlugin>(plugins);
    QpRegDetail::pushFirstComplete<CalcPlugin, CalculatorPlugin>(plugins);
    QpRegDetail::pushFirstComplete<CommandsPlugin, CustomCommandsPlugin>(plugins);
    QpRegDetail::pushFirstComplete<PowerPlansPlugin, PowerPlanPlugin>(plugins);
    QpRegDetail::pushFirstComplete<WinSettingsPlugin>(plugins);
}
