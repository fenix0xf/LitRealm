#pragma once

#include "pch.hpp"

#include <filesystem>

namespace ui
{
    struct app_paths
    {
        bool                  portable{};
        std::filesystem::path config_file; // Non-empty in portable mode.
        std::filesystem::path cache_dir;
        std::filesystem::path open_dir;
        std::filesystem::path data_dir;
    };

    // Resolves the runtime assets directory: prefers `<exe_dir>/assets` (standalone/portable/build),
    // and on non-Windows falls back to `<exe_dir>/../share/litrealm/assets` (standard FHS install).
    [[nodiscard]] std::filesystem::path resolve_assets_dir(const std::filesystem::path& exe_dir);

    // Pure path resolution helper (testable without wxApp initialization).
    // Switches to portable mode when `<exe_dir>/LitRealm.ini` or `<exe_dir>/portable` exists.
    [[nodiscard]] app_paths resolve_app_paths(const std::filesystem::path& exe_dir,
                                              const std::filesystem::path& standard_cache_root,
                                              const std::filesystem::path& standard_data_root);

    // Resolves default OS cache and data directories and initializes the active app_paths singleton.
    const app_paths& init_app_paths(const std::filesystem::path& exe_dir);

    // Installs UTF-8 local wxFileConfig when portable mode is active. Call before wxConfigBase::Get().
    void init_app_config(const app_paths& paths);

    [[nodiscard]] const app_paths& app_paths_current();
}
