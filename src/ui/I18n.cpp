#include "pch.hpp"

#include "ui/I18n.hpp"

#include <wx/intl.h>
#include <wx/translation.h>

namespace ui
{
    namespace
    {
        wxString to_wx_string(const std::filesystem::path& path)
        {
#ifdef _WIN32
            return wxString{path.wstring()};
#else
            return wxString::FromUTF8(path.string().c_str());
#endif
        }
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

        result.language           = language.ToStdString();
        result.std_catalog_loaded = translations->AddStdCatalog();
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

        for (const auto& entry : std::filesystem::directory_iterator{catalog_dir, ec})
        {
            if (ec || !entry.is_directory())
            {
                continue;
            }

            if (std::filesystem::exists(entry.path() / "LC_MESSAGES" / "litrealm.mo", ec))
            {
                result.emplace_back(entry.path().filename().string());
            }
        }

        std::ranges::sort(result);
        return result;
    }
}
