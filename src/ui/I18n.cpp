#include "pch.hpp"

#include "ui/I18n.hpp"

#include "books_common.hpp"
#include "ui/Format.hpp"

#include <wx/intl.h>
#include <wx/translation.h>

namespace ui
{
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

        wxString language;

        if (!options.language.empty())
        {
            language = wxString::FromAscii(options.language.data(), options.language.size());
        }
        else
        {
            const int system_language = wxLocale::GetSystemLanguage();
            language                  = wxLocale::GetLanguageCanonicalName(system_language);
        }

        if (!language.empty())
        {
            translations->SetLanguage(language);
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
}
