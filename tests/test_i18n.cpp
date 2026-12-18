#include "pch.hpp"

#include "test_framework.hpp"

#include "books_export.hpp"
#include "ui/Format.hpp"
#include "ui/I18n.hpp"

#include <wx/filename.h>
#include <wx/init.h>
#include <wx/stdpaths.h>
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

    tests::test_adder i18n_shipped_ru{"i18n.shipped_ru_catalog", []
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

        const auto source_po =
            std::filesystem::path{LITREALM_SOURCE_DIR} / "assets" / "i18n" / "ru" / "LC_MESSAGES" / "litrealm.po";
        std::filesystem::path catalog_root;
        bool                  cleanup_temp = false;
        std::error_code       ec;

        if (msgfmt_check == 0 && std::filesystem::exists(source_po, ec))
        {
            catalog_root = std::filesystem::temp_directory_path() / "litrealm_tests" / "i18n_shipped_ru";
            cleanup_temp = true;
            const auto mo = catalog_root / "ru" / "LC_MESSAGES" / "litrealm.mo";

            std::filesystem::remove_all(catalog_root, ec);
            std::filesystem::create_directories(mo.parent_path(), ec);

            const std::string command = std::format("msgfmt --check -o \"{}\" \"{}\"", mo.string(), source_po.string());
            const int         result  = std::system(command.c_str());

            tests::expect(result == 0, "msgfmt --check must succeed on shipped Russian PO catalog");
            tests::expect(std::filesystem::exists(mo), "compiled Russian MO catalog must exist");
        }
        else
        {
            // When msgfmt or the build-host source tree is unavailable (e.g. Windows/Wine), fall back to
            // the host-compiled catalog next to the test binary.
            const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
            const auto       prebuilt_root = ui::to_fs_path(executable.GetPath()) / "assets" / "i18n";
            const auto       prebuilt_mo   = prebuilt_root / "ru" / "LC_MESSAGES" / "litrealm.mo";

            if (!std::filesystem::exists(prebuilt_mo, ec))
            {
                if (msgfmt_check == 0)
                {
                    tests::expect(false, "shipped Russian PO catalog and precompiled MO catalog are both missing");
                }
                else
                {
                    tests::skip("msgfmt not found and precompiled Russian catalog missing");
                }
                return;
            }
            catalog_root = prebuilt_root;
        }

        const auto options = ui::i18n_options{.catalog_dir = catalog_root, .language = "ru"};
        const auto i18n    = ui::init_i18n(options);

        tests::expect(i18n.app_catalog_loaded, "shipped Russian catalog must load");
        tests::expect(wxGetTranslation("Settings", "litrealm") == wxString::FromUTF8("Настройки"),
                      "Settings translation");
        tests::expect(wxGetTranslation("Classic Light", "litrealm") == wxString::FromUTF8("Классическая светлая"),
                      "Classic Light translation");
        tests::expect(wxGetTranslation("Classic Dark", "litrealm") == wxString::FromUTF8("Классическая тёмная"),
                      "Classic Dark translation");
        tests::expect(wxGetTranslation("Shown %s of %s", "litrealm") == wxString::FromUTF8("Показано %s из %s"),
                      "Shown X of Y translation");
        tests::expect(wxGetTranslation("Save as %s", "litrealm") == wxString::FromUTF8("Сохранить как %s"),
                      "Save as format translation");
        tests::expect(wxGetTranslation("Open folder", "litrealm") == wxString::FromUTF8("Открыть папку"),
                      "Open folder translation");

        tests::expect(wxGetTranslation("Deleted", "litrealm") == wxString::FromUTF8("Удалённые"),
                      "Segmented filter Deleted translation");
        tests::expect(wxGETTEXT_IN_CONTEXT("book status", "Deleted") == wxString::FromUTF8("Удалена"),
                      "Book status Deleted badge translation");

        tests::expect(wxPLURAL("Found %s book", "Found %s books", 1) == wxString::FromUTF8("Найдена %s книга"),
                      "Found books singular (1)");
        tests::expect(wxPLURAL("Found %s book", "Found %s books", 2) == wxString::FromUTF8("Найдены %s книги"),
                      "Found books paucal (2)");
        tests::expect(wxPLURAL("Found %s book", "Found %s books", 5) == wxString::FromUTF8("Найдено %s книг"),
                      "Found books plural (5)");
        tests::expect(wxPLURAL("Found %s book", "Found %s books", 11) == wxString::FromUTF8("Найдено %s книг"),
                      "Found books teen (11)");
        tests::expect(wxPLURAL("Found %s book", "Found %s books", 21) == wxString::FromUTF8("Найдена %s книга"),
                      "Found books 21");

        tests::expect(wxPLURAL("Save %s book", "Save %s books", 1) == wxString::FromUTF8("Сохранить %s книгу"),
                      "Save books singular (1)");
        tests::expect(wxPLURAL("Save %s book", "Save %s books", 3) == wxString::FromUTF8("Сохранить %s книги"),
                      "Save books paucal (3)");
        tests::expect(wxPLURAL("Save %s book", "Save %s books", 5) == wxString::FromUTF8("Сохранить %s книг"),
                      "Save books plural (5)");

        const auto valid_template = litrealm::validate_filename_template("");
        tests::expect(!valid_template && valid_template.error() == "шаблон имени файла пуст",
                      "shipped backend error translation");

        if (cleanup_temp)
        {
            std::filesystem::remove_all(catalog_root, ec);
        }
    }};
}
