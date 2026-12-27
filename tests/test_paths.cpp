#include "pch.hpp"

#include "test_framework.hpp"

#include "fs_atomic.hpp"
#include "ui/AppPaths.hpp"
#include "ui/Format.hpp"

#include <wx/fileconf.h>

#include <filesystem>
#include <fstream>

namespace
{
    void test_portable_and_standard_paths()
    {
        const auto base = std::filesystem::temp_directory_path() / "litrealm_test_paths";
        std::error_code ec;
        std::filesystem::remove_all(base, ec);
        std::filesystem::create_directories(base / "exe", ec);

        const auto std_cache = base / "std_cache";
        const auto std_data  = base / "std_data";

        // 1. Standard mode when no marker exists.
        {
            const auto p = ui::resolve_app_paths(base / "exe", std_cache, std_data);
            tests::expect(!p.portable, "standard mode when neither LitRealm.ini nor portable exists");
            tests::expect(p.config_file.empty(), "standard mode config_file empty");
            tests::expect(p.cache_dir == std_cache / "cache", "standard cache_dir");
            tests::expect(p.open_dir == std_cache / "open", "standard open_dir");
            tests::expect(p.data_dir == std_data, "standard data_dir");
        }

        // 2. Portable mode triggered by `portable` marker file.
        {
            std::ofstream{base / "exe" / "portable"} << "";
            const auto p = ui::resolve_app_paths(base / "exe", std_cache, std_data);
            tests::expect(p.portable, "portable mode with marker file");
            tests::expect(p.config_file == base / "exe" / "LitRealm.ini", "portable config file");
            tests::expect(p.data_dir == base / "exe" / "data", "portable data_dir");
            tests::expect(p.cache_dir == base / "exe" / "data" / "cache", "portable cache_dir");
            tests::expect(p.open_dir == base / "exe" / "data" / "open", "portable open_dir");
            std::filesystem::remove(base / "exe" / "portable", ec);
        }

        // 3. Portable mode triggered by `LitRealm.ini` + UTF-8 wxFileConfig round-trip.
        {
            const auto ini = base / "exe" / "LitRealm.ini";
            std::ofstream{ini} << "";
            const auto p = ui::resolve_app_paths(base / "exe", std_cache, std_data);
            tests::expect(p.portable && p.config_file == ini, "portable mode with LitRealm.ini");

            const wxString cyrillic = wxString::FromUTF8("/tmp/Библиотека/Флибуста.inpx");
            {
                wxFileConfig cfg("LitRealm",
                                 "LitRealm",
                                 ui::to_wx_string(ini),
                                 wxEmptyString,
                                 wxCONFIG_USE_LOCAL_FILE,
                                 wxConvUTF8);
                cfg.Write("library/inpx_path", cyrillic);
                tests::expect(cfg.Flush(), "wxFileConfig flush succeeded");
            }
            {
                wxFileConfig cfg("LitRealm",
                                 "LitRealm",
                                 ui::to_wx_string(ini),
                                 wxEmptyString,
                                 wxCONFIG_USE_LOCAL_FILE,
                                 wxConvUTF8);
                wxString read_back;
                tests::expect(cfg.Read("library/inpx_path", &read_back), "wxFileConfig read succeeded");
                tests::expect(read_back == cyrillic, "UTF-8 Cyrillic path round-tripped cleanly");
            }
        }

        // 4. Shared atomic_replace overwrites existing target cleanly.
        {
            const auto target = base / "target.txt";
            const auto tmp    = base / "target.txt.tmp";
            std::ofstream{target} << "old";
            std::ofstream{tmp} << "new-content";
            const auto res = litrealm::atomic_replace(tmp, target);
            tests::expect(res.has_value(), "atomic_replace succeeded");
            tests::expect(!std::filesystem::exists(tmp), "tmp removed after replace");
            std::ifstream in{target};
            std::string   content;
            std::getline(in, content);
            tests::expect(content == "new-content", "target has new content");
        }

        // 5. Runtime assets directory resolution (local preferred, FHS fallback on non-Windows).
        {
            const auto prefix     = base / "fhs_prefix";
            const auto bin_dir    = prefix / "bin";
            const auto fhs_assets = prefix / "share" / "litrealm" / "assets";
            std::filesystem::create_directories(bin_dir, ec);

            // Neither exists -> defaults to `<exe_dir>/assets`.
            tests::expect(ui::resolve_assets_dir(bin_dir) == bin_dir / "assets",
                          "resolve_assets_dir falls back to <exe_dir>/assets when missing");

            // Only FHS share/litrealm/assets exists.
            std::filesystem::create_directories(fhs_assets, ec);
#ifdef _WIN32
            tests::expect(ui::resolve_assets_dir(bin_dir) == bin_dir / "assets",
                          "Windows keeps <exe_dir>/assets");
#else
            tests::expect(ui::resolve_assets_dir(bin_dir) == fhs_assets,
                          "non-Windows falls back to <prefix>/share/litrealm/assets");
            tests::expect(ui::resolve_assets_dir(bin_dir / "") == fhs_assets,
                          "resolve_assets_dir handles trailing slash on exe_dir");
#endif

            // Local `<exe_dir>/assets` takes precedence over FHS share dir.
            const auto local_assets = bin_dir / "assets";
            std::filesystem::create_directories(local_assets, ec);
            tests::expect(ui::resolve_assets_dir(bin_dir) == local_assets,
                          "local <exe_dir>/assets overrides FHS share dir");
        }

        std::filesystem::remove_all(base, ec);
    }

    tests::test_adder reg_paths{"paths.portable_and_atomic_replace", test_portable_and_standard_paths};
}
