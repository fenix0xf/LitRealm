#include "pch.hpp"

#include "test_framework.hpp"

#include "ui/I18n.hpp"

#include <wx/init.h>
#include <wx/translation.h>

namespace
{
    tests::test_adder i18n_catalog{"i18n.catalog", []
    {
        wxInitializer initializer;

        if (!initializer.IsOk())
        {
            tests::note("wxWidgets initialization failed, skipping");
            return;
        }
#ifdef _WIN32
        const int msgfmt_check = std::system("msgfmt --version >NUL 2>&1");
#else
        const int msgfmt_check = std::system("msgfmt --version >/dev/null 2>&1");
#endif

        if (msgfmt_check != 0)
        {
            tests::note("msgfmt not found, skipping");
            return;
        }

        const auto root = std::filesystem::temp_directory_path() / "litrealm_tests" / "i18n_ru";
        const auto po   = root / "ru" / "LC_MESSAGES" / "litrealm.po";
        const auto mo   = root / "ru" / "LC_MESSAGES" / "litrealm.mo";

        std::error_code ec;
        std::filesystem::remove_all(root, ec);
        std::filesystem::create_directories(po.parent_path(), ec);

        {
            std::ofstream stream{po};
            stream << "msgid \"\"\n"
                      "msgstr \"\"\n"
                      "\"Content-Type: text/plain; charset=UTF-8\\n\"\n"
                      "\n"
                      "msgid \"Hello\"\n"
                      "msgstr \"Привет\"\n";
        }

        const std::string command = std::format("msgfmt -o \"{}\" \"{}\"", mo.string(), po.string());
        const int         result  = std::system(command.c_str());

        tests::expect(result == 0, "msgfmt must build the test catalog");
        tests::expect(std::filesystem::exists(mo), "test catalog must exist");

        const auto options = ui::i18n_options{.catalog_dir = root, .language = "ru"};
        const auto i18n    = ui::init_i18n(options);

        tests::expect(i18n.app_catalog_loaded, "litrealm catalog must load");
        tests::expect(wxGetTranslation("Hello", "litrealm") == wxString::FromUTF8("Привет"),
                      "translated string must be returned");

        const auto languages = ui::available_translations(root);

        tests::expect(languages.size() == 1 && languages.front() == "ru", "available translations list");

        std::filesystem::remove_all(root, ec);
    }};
}
