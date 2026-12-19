#include "pch.hpp"

#include "ui/I18n.hpp"

#include "books_common.hpp"
#include "ui/Format.hpp"

#include <wx/intl.h>
#include <wx/translation.h>

namespace ui
{
    std::string canonical_language_code(const std::string_view code)
    {
        if (code.empty())
        {
            return {};
        }

        wxString normalized = wxString::FromUTF8(code.data(), code.size());
        normalized.Replace("-", "_");
        if (const auto* info = wxLocale::FindLanguageInfo(normalized); info && !info->CanonicalName.empty())
        {
            return info->CanonicalName.ToStdString(wxConvUTF8);
        }

        return std::string{code};
    }

    wxString language_label(const std::string_view code)
    {
        const wxString code_string = wxString::FromUTF8(code.data(), code.size());
        wxString       normalized  = code_string;
        normalized.Replace("-", "_");

        if (const auto* info = wxLocale::FindLanguageInfo(normalized); info)
        {
            return info->Description + wxString::FromUTF8(" — ") + code_string;
        }

        return code_string;
    }

    i18n_result init_i18n(const i18n_options& options)
    {
        i18n_result result;

        auto* translations = new wxTranslations();
        translations->SetLoader(new wxFileTranslationsLoader);
        wxTranslations::Set(translations);

        if (!options.catalog_dir.empty())
        {
            wxFileTranslationsLoader::AddCatalogLookupPathPrefix(to_wx_string(options.catalog_dir));
        }

        // Leave wxTranslations language empty for "System default" so wxLocaleIdent::GetBestMatch
        // matches preferred UI languages (including region-qualified catalogs like zh_CN and pt_BR).
        if (!options.language.empty())
        {
            const std::string canonical = canonical_language_code(options.language);
            translations->SetLanguage(wxString::FromUTF8(canonical.data(), canonical.size()));
        }

        translations->AddStdCatalog();
        result.app_catalog_loaded = translations->AddCatalog("litrealm");

        return result;
    }

    std::vector<std::string> available_translations(const std::filesystem::path& catalog_dir)
    {
        std::vector<std::string> result;
        std::error_code          ec;

        if (!std::filesystem::is_directory(catalog_dir, ec))
        {
            return result;
        }

        std::filesystem::directory_iterator it{catalog_dir, ec};

        if (ec)
        {
            return result;
        }

        const std::filesystem::directory_iterator end;

        while (it != end)
        {
            std::error_code entry_ec;

            if (it->is_directory(entry_ec) && !entry_ec)
            {
                if (std::filesystem::exists(it->path() / "LC_MESSAGES" / "litrealm.mo", entry_ec) && !entry_ec)
                {
                    result.emplace_back(litrealm::path_to_utf8(it->path().filename()));
                }
            }

            it.increment(ec);

            if (ec)
            {
                break;
            }
        }

        std::ranges::sort(result);
        return result;
    }

    std::vector<ui_language_entry> ui_languages(const std::filesystem::path& catalog_dir)
    {
        std::vector<ui_language_entry> entries;
        entries.push_back({"en", language_label("en")});

        for (const auto& code : available_translations(catalog_dir))
        {
            if (code == "en")
            {
                continue;
            }
            entries.push_back({code, language_label(code)});
        }

        std::ranges::sort(entries, [](const ui_language_entry& a, const ui_language_entry& b)
        {
            return a.label.CmpNoCase(b.label) < 0;
        });

        return entries;
    }
}
