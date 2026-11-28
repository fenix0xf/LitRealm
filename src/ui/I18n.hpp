#pragma once

#include "pch.hpp"

namespace ui
{
    struct i18n_options
    {
        std::filesystem::path catalog_dir;
        std::string           language; // empty = system language
    };

    struct i18n_result
    {
        bool        app_catalog_loaded{};
        bool        std_catalog_loaded{};
        std::string language;
    };

    i18n_result init_i18n(const i18n_options& options);

    std::vector<std::string> available_translations(const std::filesystem::path& catalog_dir);
}
