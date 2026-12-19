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
        bool app_catalog_loaded{};
    };

    struct ui_language_entry
    {
        std::string code;
        wxString    label;
    };

    i18n_result init_i18n(const i18n_options& options);

    std::string canonical_language_code(std::string_view code);

    wxString language_label(std::string_view code);

    std::vector<std::string> available_translations(const std::filesystem::path& catalog_dir);

    std::vector<ui_language_entry> ui_languages(const std::filesystem::path& catalog_dir);
}
