#include "pch.hpp"

#include "test_framework.hpp"

#include "books_export.hpp"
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
            tests::skip("wxWidgets initialization failed");
            return;
        }
#ifdef _WIN32
        const int msgfmt_check = std::system("msgfmt --version >NUL 2>&1");
#else
        const int msgfmt_check = std::system("msgfmt --version >/dev/null 2>&1");
#endif

        if (msgfmt_check != 0)
        {
            tests::skip("msgfmt not found");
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
                      "\"Language: ru\\n\"\n"
                      "\"Plural-Forms: nplurals=3; plural=(n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);\\n\"\n"
                      "\n"
                      "msgid \"Hello\"\n"
                      "msgstr \"Привет\"\n"
                      "\n"
                      "msgid \"filename template is empty\"\n"
                      "msgstr \"шаблон имени пуст\"\n"
                      "\n"
                      "msgid \"unknown filename variable: %s\"\n"
                      "msgstr \"неизвестная переменная имени файла: %s\"\n"
                      "\n"
                      "msgid \"First author: last, first, and middle name\"\n"
                      "msgstr \"Первый автор: фамилия, имя и отчество\"\n"
                      "\n"
                      "msgid \"%d file\"\n"
                      "msgid_plural \"%d files\"\n"
                      "msgstr[0] \"%d файл\"\n"
                      "msgstr[1] \"%d файла\"\n"
                      "msgstr[2] \"%d файлов\"\n";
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

        // Backend messages shown in dialogs go through gettext too.
        const auto valid_template = litrealm::validate_filename_template("");
        tests::expect(!valid_template && valid_template.error() == "шаблон имени пуст",
                      "backend error message must be translated");

        const auto unknown_variable = litrealm::validate_filename_template("{bogus}");
        tests::expect(!unknown_variable && unknown_variable.error() == "неизвестная переменная имени файла: {bogus}",
                      "translated backend message must keep the substituted value");

        const auto description = wxGetTranslation(
            wxString::FromUTF8(litrealm::filename_variables().front().description.data(),
                               litrealm::filename_variables().front().description.size()));
        tests::expect(description == wxString::FromUTF8("Первый автор: фамилия, имя и отчество"),
                      "filename variable description must be translated");

        tests::expect(wxPLURAL("%d file", "%d files", 1) == wxString::FromUTF8("%d файл"), "singular plural form");
        tests::expect(wxPLURAL("%d file", "%d files", 3) == wxString::FromUTF8("%d файла"), "paucal plural form");
        tests::expect(wxPLURAL("%d file", "%d files", 5) == wxString::FromUTF8("%d файлов"), "plural form");

        const auto languages = ui::available_translations(root);

        tests::expect(languages.size() == 1 && languages.front() == "ru", "available translations list");

        std::filesystem::remove_all(root, ec);
    }};
}
