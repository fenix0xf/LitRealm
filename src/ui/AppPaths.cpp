#include "pch.hpp"

#include "ui/AppPaths.hpp"

#include "ui/Format.hpp"

#include <wx/config.h>
#include <wx/fileconf.h>
#include <wx/stdpaths.h>

#include <cstdlib>

namespace ui
{
    namespace
    {
        std::filesystem::path default_standard_cache_root()
        {
#ifdef _WIN32
            return to_fs_path(wxStandardPaths::Get().GetUserLocalDataDir());
#else
            if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg != '\0')
            {
                return std::filesystem::path{xdg} / "LitRealm";
            }

            if (const char* home = std::getenv("HOME"); home && *home != '\0')
            {
                return std::filesystem::path{home} / ".cache" / "LitRealm";
            }

            return std::filesystem::temp_directory_path() / "LitRealm";
#endif
        }

        std::filesystem::path default_standard_data_root()
        {
#ifdef _WIN32
            return to_fs_path(wxStandardPaths::Get().GetUserLocalDataDir());
#else
            if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg != '\0')
            {
                return std::filesystem::path{xdg} / "LitRealm";
            }

            if (const char* home = std::getenv("HOME"); home && *home != '\0')
            {
                return std::filesystem::path{home} / ".local" / "share" / "LitRealm";
            }

            return std::filesystem::temp_directory_path() / "LitRealm";
#endif
        }

        app_paths g_paths;
        bool      g_paths_initialized{};
    }

    std::filesystem::path resolve_assets_dir(const std::filesystem::path& exe_dir)
    {
        if (exe_dir.empty())
        {
            return std::filesystem::path{"assets"};
        }

        std::error_code ec;
        const auto      local_assets = exe_dir / "assets";
        if (std::filesystem::is_directory(local_assets, ec) && !ec)
        {
            return local_assets;
        }

#ifndef _WIN32
        // Standard FHS install layout: <prefix>/bin/LitRealm -> <prefix>/share/litrealm/assets.
        auto normalized = exe_dir.lexically_normal();
        if (!normalized.has_filename() && normalized != normalized.root_path())
        {
            normalized = normalized.parent_path();
        }
        const auto parent = normalized.parent_path();
        if (!parent.empty())
        {
            ec.clear();
            const auto fhs_assets = parent / "share" / "litrealm" / "assets";
            if (std::filesystem::is_directory(fhs_assets, ec) && !ec)
            {
                return fhs_assets;
            }
        }
#endif

        return local_assets;
    }

    app_paths resolve_app_paths(const std::filesystem::path& exe_dir,
                                const std::filesystem::path& standard_cache_root,
                                const std::filesystem::path& standard_data_root)
    {
        app_paths       result;
        std::error_code ec1;
        std::error_code ec2;

        const bool has_ini    = !exe_dir.empty() && std::filesystem::exists(exe_dir / "LitRealm.ini", ec1) && !ec1;
        const bool has_marker = !exe_dir.empty() && std::filesystem::exists(exe_dir / "portable", ec2) && !ec2;

        if (has_ini || has_marker)
        {
            result.portable    = true;
            result.config_file = exe_dir / "LitRealm.ini";
            result.data_dir    = exe_dir / "data";
            result.cache_dir   = result.data_dir / "cache";
            result.open_dir    = result.data_dir / "open";
            return result;
        }

        result.portable  = false;
        result.cache_dir = standard_cache_root / "cache";
        result.open_dir  = standard_cache_root / "open";
        result.data_dir  = standard_data_root;
        return result;
    }

    const app_paths& init_app_paths(const std::filesystem::path& exe_dir)
    {
        g_paths             = resolve_app_paths(exe_dir, default_standard_cache_root(), default_standard_data_root());
        g_paths_initialized = true;
        return g_paths;
    }

    void init_app_config(const app_paths& paths)
    {
        if (!paths.portable || paths.config_file.empty())
        {
            return;
        }

        // Use explicit local-file mode and UTF-8 so Linux does not read /etc/LitRealm.conf
        // and Windows preserves Cyrillic/Unicode paths without a UTF-8 BOM.
        auto* file_config = new wxFileConfig("LitRealm",
                                             "LitRealm",
                                             to_wx_string(paths.config_file),
                                             wxEmptyString,
                                             wxCONFIG_USE_LOCAL_FILE,
                                             wxConvUTF8);
        delete wxConfigBase::Set(file_config);
    }

    const app_paths& app_paths_current()
    {
        if (!g_paths_initialized)
        {
            g_paths             = resolve_app_paths({}, default_standard_cache_root(), default_standard_data_root());
            g_paths_initialized = true;
        }

        return g_paths;
    }
}
