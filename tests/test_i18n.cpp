#include "pch.hpp"

#include "test_framework.hpp"

#include "books_export.hpp"
#include "ui/Format.hpp"
#include "ui/I18n.hpp"

#include <wx/filename.h>
#include <wx/init.h>
#include <wx/intl.h>
#include <wx/stdpaths.h>
#include <wx/translation.h>
#include <wx/utils.h>

#include <array>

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

    tests::test_adder i18n_explicit_english{"i18n.explicit_english", []
    {
        wxInitializer initializer;

        if (!initializer.IsOk())
        {
            tests::skip("wxWidgets initialization failed");
            return;
        }

        const auto* en_info = wxLocale::FindLanguageInfo("en");
        tests::expect(en_info != nullptr && en_info->Description == "English",
                      "English language metadata must resolve");

        // First activate Russian via WXLANGUAGE and explicit ru catalog, then force English.
        tests::expect(wxSetEnv("WXLANGUAGE", "ru"), "wxSetEnv(WXLANGUAGE=ru) must succeed");

        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        const auto       prebuilt_root = ui::to_fs_path(executable.GetPath()) / "assets" / "i18n";

        std::error_code ec;
        if (std::filesystem::exists(prebuilt_root / "ru" / "LC_MESSAGES" / "litrealm.mo", ec))
        {
            const auto ru = ui::init_i18n({.catalog_dir = prebuilt_root, .language = ""});
            tests::expect(ru.app_catalog_loaded, "Russian catalog must load from WXLANGUAGE=ru before forcing English");
            tests::expect(wxGetTranslation("Settings", "litrealm") == wxString::FromUTF8("Настройки"),
                          "Russian translation active before switching to English");
        }

        const auto en = ui::init_i18n({.catalog_dir = prebuilt_root, .language = "en"});

        tests::expect(en.app_catalog_loaded, "explicit English selection must succeed without a .mo file");
        tests::expect(wxGetTranslation("Settings", "litrealm") == "Settings",
                      "Settings stays in English when language is forced to en");
        tests::expect(wxGETTEXT_IN_CONTEXT("book status", "Deleted") == "Deleted",
                      "Context translation stays in English when language is forced to en");
        tests::expect(wxPLURAL("Found %s book", "Found %s books", 2) == "Found %s books",
                      "Plural stays in English when language is forced to en");

        const auto valid_template = litrealm::validate_filename_template("");
        tests::expect(!valid_template && valid_template.error() == "filename template is empty",
                      "backend error message stays in English when language is forced to en");
    }};

    struct shipped_catalog_spec
    {
        const char* code;
        const char* nplurals_prefix;
        const char* settings;
        const char* book_status_deleted;
        const char* empty_template_err;
        const char* found_0;
        const char* found_1;
        const char* found_2;
        const char* found_5;
        const char* found_11;
        const char* found_12;
        const char* found_21;
        const char* found_22;
    };

    constexpr std::array<shipped_catalog_spec, 13> shipped_catalogs{{
        {
            "be",
            "nplurals=3;",
            "Налады",
            "Выдалена",
            "шаблон імя файла пусты",
            "Знойдзена %s кніг",
            "Знойдзена %s кніга",
            "Знойдзены %s кнігі",
            "Знойдзена %s кніг",
            "Знойдзена %s кніг",
            "Знойдзена %s кніг",
            "Знойдзена %s кніга",
            "Знойдзены %s кнігі",
        },
        {
            "cs",
            "nplurals=3;",
            "Nastavení",
            "Smazána",
            "šablona názvu souboru je prázdná",
            "Nalezeno %s knih",
            "Nalezena %s kniha",
            "Nalezeny %s knihy",
            "Nalezeno %s knih",
            "Nalezeno %s knih",
            "Nalezeno %s knih",
            "Nalezeno %s knih",
            "Nalezeno %s knih",
        },
        {
            "de",
            "nplurals=2;",
            "Einstellungen",
            "Gelöscht",
            "Dateinamensvorlage ist leer",
            "%s Bücher gefunden",
            "%s Buch gefunden",
            "%s Bücher gefunden",
            "%s Bücher gefunden",
            "%s Bücher gefunden",
            "%s Bücher gefunden",
            "%s Bücher gefunden",
            "%s Bücher gefunden",
        },
        {
            "es",
            "nplurals=2;",
            "Configuración",
            "Eliminado",
            "la plantilla de nombre de archivo está vacía",
            "%s libros encontrados",
            "%s libro encontrado",
            "%s libros encontrados",
            "%s libros encontrados",
            "%s libros encontrados",
            "%s libros encontrados",
            "%s libros encontrados",
            "%s libros encontrados",
        },
        {
            "fr",
            "nplurals=2;",
            "Paramètres",
            "Supprimé",
            "le modèle de nom de fichier est vide",
            "%s livre trouvé",
            "%s livre trouvé",
            "%s livres trouvés",
            "%s livres trouvés",
            "%s livres trouvés",
            "%s livres trouvés",
            "%s livres trouvés",
            "%s livres trouvés",
        },
        {
            "it",
            "nplurals=2;",
            "Impostazioni",
            "Eliminato",
            "il modello del nome file è vuoto",
            "%s libri trovati",
            "%s libro trovato",
            "%s libri trovati",
            "%s libri trovati",
            "%s libri trovati",
            "%s libri trovati",
            "%s libri trovati",
            "%s libri trovati",
        },
        {
            "ja",
            "nplurals=1;",
            "設定",
            "削除済み",
            "ファイル名テンプレートが空です",
            "%s 冊見つかりました",
            "%s 冊見つかりました",
            "%s 冊見つかりました",
            "%s 冊見つかりました",
            "%s 冊見つかりました",
            "%s 冊見つかりました",
            "%s 冊見つかりました",
            "%s 冊見つかりました",
        },
        {
            "pl",
            "nplurals=3;",
            "Ustawienia",
            "Usunięta",
            "szablon nazwy pliku jest pusty",
            "Znaleziono %s książek",
            "Znaleziono %s książkę",
            "Znaleziono %s książki",
            "Znaleziono %s książek",
            "Znaleziono %s książek",
            "Znaleziono %s książek",
            "Znaleziono %s książek",
            "Znaleziono %s książki",
        },
        {
            "pt_BR",
            "nplurals=2;",
            "Configurações",
            "Excluído",
            "o modelo de nome de arquivo está vazio",
            "%s livro encontrado",
            "%s livro encontrado",
            "%s livros encontrados",
            "%s livros encontrados",
            "%s livros encontrados",
            "%s livros encontrados",
            "%s livros encontrados",
            "%s livros encontrados",
        },
        {
            "ru",
            "nplurals=3;",
            "Настройки",
            "Удалена",
            "шаблон имени файла пуст",
            "Найдено %s книг",
            "Найдена %s книга",
            "Найдены %s книги",
            "Найдено %s книг",
            "Найдено %s книг",
            "Найдено %s книг",
            "Найдена %s книга",
            "Найдены %s книги",
        },
        {
            "tr",
            "nplurals=2;",
            "Ayarlar",
            "Silindi",
            "dosya adı şablonu boş",
            "%s kitap bulundu",
            "%s kitap bulundu",
            "%s kitap bulundu",
            "%s kitap bulundu",
            "%s kitap bulundu",
            "%s kitap bulundu",
            "%s kitap bulundu",
            "%s kitap bulundu",
        },
        {
            "uk",
            "nplurals=3;",
            "Налаштування",
            "Видалена",
            "шаблон імені файлу порожній",
            "Знайдено %s книг",
            "Знайдено %s книгу",
            "Знайдено %s книги",
            "Знайдено %s книг",
            "Знайдено %s книг",
            "Знайдено %s книг",
            "Знайдено %s книгу",
            "Знайдено %s книги",
        },
        {
            "zh_CN",
            "nplurals=1;",
            "设置",
            "已删除",
            "文件名模板为空",
            "找到 %s 本书",
            "找到 %s 本书",
            "找到 %s 本书",
            "找到 %s 本书",
            "找到 %s 本书",
            "找到 %s 本书",
            "找到 %s 本书",
            "找到 %s 本书",
        },
    }};

    void verify_all_shipped_catalogs(const std::filesystem::path& catalog_root)
    {
        const auto               discovered = ui::available_translations(catalog_root);
        std::vector<std::string> expected_codes;
        expected_codes.reserve(shipped_catalogs.size());
        for (const auto& spec : shipped_catalogs)
        {
            expected_codes.emplace_back(spec.code);
            const auto* info = wxLocale::FindLanguageInfo(spec.code);
            tests::expect(info != nullptr && !info->Description.empty(),
                          std::format("wxLocale metadata must resolve for {}", spec.code));
        }
        tests::expect(discovered == expected_codes, "available_translations must list all 13 shipped catalogs");

        for (const auto& spec : shipped_catalogs)
        {
            const auto i18n = ui::init_i18n({.catalog_dir = catalog_root, .language = spec.code});
            tests::expect(i18n.app_catalog_loaded, std::format("catalog {} must load", spec.code));

            const wxString plural_hdr = wxTranslations::Get()->GetHeaderValue("Plural-Forms", "litrealm");
            tests::expect(plural_hdr.Contains(spec.nplurals_prefix),
                          std::format("catalog {} Plural-Forms header must contain {}", spec.code, spec.nplurals_prefix));

            tests::expect(wxGetTranslation("Settings", "litrealm") == wxString::FromUTF8(spec.settings),
                          std::format("{} Settings translation", spec.code));
            tests::expect(wxGETTEXT_IN_CONTEXT("book status", "Deleted") == wxString::FromUTF8(spec.book_status_deleted),
                          std::format("{} book status Deleted translation", spec.code));

            const auto valid_template = litrealm::validate_filename_template("");
            tests::expect(!valid_template && valid_template.error() == spec.empty_template_err,
                          std::format("{} backend error translation", spec.code));

            tests::expect(wxPLURAL("Found %s book", "Found %s books", 0) == wxString::FromUTF8(spec.found_0),
                          std::format("{} plural n=0", spec.code));
            tests::expect(wxPLURAL("Found %s book", "Found %s books", 1) == wxString::FromUTF8(spec.found_1),
                          std::format("{} plural n=1", spec.code));
            tests::expect(wxPLURAL("Found %s book", "Found %s books", 2) == wxString::FromUTF8(spec.found_2),
                          std::format("{} plural n=2", spec.code));
            tests::expect(wxPLURAL("Found %s book", "Found %s books", 5) == wxString::FromUTF8(spec.found_5),
                          std::format("{} plural n=5", spec.code));
            tests::expect(wxPLURAL("Found %s book", "Found %s books", 11) == wxString::FromUTF8(spec.found_11),
                          std::format("{} plural n=11", spec.code));
            tests::expect(wxPLURAL("Found %s book", "Found %s books", 12) == wxString::FromUTF8(spec.found_12),
                          std::format("{} plural n=12", spec.code));
            tests::expect(wxPLURAL("Found %s book", "Found %s books", 21) == wxString::FromUTF8(spec.found_21),
                          std::format("{} plural n=21", spec.code));
            tests::expect(wxPLURAL("Found %s book", "Found %s books", 22) == wxString::FromUTF8(spec.found_22),
                          std::format("{} plural n=22", spec.code));
        }
    }

    tests::test_adder i18n_shipped_all{"i18n.shipped_catalogs", []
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
        const auto      source_i18n = std::filesystem::path{LITREALM_SOURCE_DIR} / "assets" / "i18n";
        std::error_code ec;
        if (msgfmt_check != 0 || !std::filesystem::is_directory(source_i18n, ec))
        {
            tests::skip("msgfmt or source assets/i18n directory not available");
            return;
        }

        const auto temp_root = std::filesystem::temp_directory_path() / "litrealm_tests" / "i18n_shipped_all";
        std::filesystem::remove_all(temp_root, ec);

        for (const auto& spec : shipped_catalogs)
        {
            const auto po = source_i18n / spec.code / "LC_MESSAGES" / "litrealm.po";
            const auto mo = temp_root / spec.code / "LC_MESSAGES" / "litrealm.mo";
            tests::expect(std::filesystem::exists(po, ec), std::format("PO file must exist for {}", spec.code));
            std::filesystem::create_directories(mo.parent_path(), ec);

            const std::string command = std::format("msgfmt --check -o \"{}\" \"{}\"", mo.string(), po.string());
            const int         result  = std::system(command.c_str());
            tests::expect(result == 0, std::format("msgfmt --check must succeed for {}", spec.code));
            tests::expect(std::filesystem::exists(mo, ec), std::format("compiled MO must exist for {}", spec.code));
        }

        verify_all_shipped_catalogs(temp_root);
        std::filesystem::remove_all(temp_root, ec);
    }};

    tests::test_adder i18n_prebuilt_all{"i18n.prebuilt_catalogs", []
    {
        wxInitializer initializer;

        if (!initializer.IsOk())
        {
            tests::skip("wxWidgets initialization failed");
            return;
        }

        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        const auto       prebuilt_root = ui::to_fs_path(executable.GetPath()) / "assets" / "i18n";
        std::error_code  ec;
        if (!std::filesystem::is_directory(prebuilt_root, ec))
        {
            tests::skip("prebuilt assets/i18n directory not present next to test binary");
            return;
        }

        verify_all_shipped_catalogs(prebuilt_root);
    }};

    tests::test_adder i18n_system_default{"i18n.system_default_matching", []
    {
        wxInitializer initializer;

        if (!initializer.IsOk())
        {
            tests::skip("wxWidgets initialization failed");
            return;
        }

        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        const auto       prebuilt_root = ui::to_fs_path(executable.GetPath()) / "assets" / "i18n";
        if (ui::available_translations(prebuilt_root).size() != shipped_catalogs.size())
        {
            tests::skip("all prebuilt catalogs must be present next to test binary");
            return;
        }

        struct match_case
        {
            const char* wx_language;
            bool        expect_loaded;
            const char* expected_settings;
        };

        constexpr std::array<match_case, 6> cases{{
            {"zh-Hans-CN", true, "设置"},
            {"zh-SG", true, "设置"},
            {"zh-TW", false, "Settings"},
            {"pt-BR", true, "Configurações"},
            {"pt-PT", true, "Configurações"},
            {"uk-UA", true, "Налаштування"},
        }};

        for (const auto& c : cases)
        {
            tests::expect(wxSetEnv("WXLANGUAGE", c.wx_language),
                          std::format("wxSetEnv(WXLANGUAGE={}) must succeed", c.wx_language));
            const auto i18n = ui::init_i18n({.catalog_dir = prebuilt_root, .language = ""});
            tests::expect(i18n.app_catalog_loaded == c.expect_loaded,
                          std::format("system default load state for WXLANGUAGE={}", c.wx_language));
            tests::expect(wxGetTranslation("Settings", "litrealm") == wxString::FromUTF8(c.expected_settings),
                          std::format("system default Settings translation for WXLANGUAGE={}", c.wx_language));
        }
    }};

    tests::test_adder i18n_canonical_and_dropdown{"i18n.canonical_and_dropdown", []
    {
        wxInitializer initializer;

        if (!initializer.IsOk())
        {
            tests::skip("wxWidgets initialization failed");
            return;
        }

        tests::expect(ui::canonical_language_code("pt-BR") == "pt_BR", "canonicalize pt-BR");
        tests::expect(ui::canonical_language_code("zh-CN") == "zh_CN", "canonicalize zh-CN");
        tests::expect(ui::canonical_language_code("pt_br") == "pt_BR", "canonicalize pt_br");
        tests::expect(ui::canonical_language_code("EN") == "en", "canonicalize EN");
        tests::expect(ui::canonical_language_code("RU") == "ru", "canonicalize RU");
        tests::expect(ui::canonical_language_code("xx_CUSTOM") == "xx_CUSTOM", "preserve unknown code");

        tests::expect(ui::language_label("en") == wxString::FromUTF8("English — en"), "English label");
        tests::expect(ui::language_label("pt_BR") == wxString::FromUTF8("Portuguese (Brazil) — pt_BR"), "pt_BR label");
        tests::expect(ui::language_label("pt-PT") == wxString::FromUTF8("Portuguese (Portugal) — pt-PT"),
                      "unshipped hyphenated code label");
        tests::expect(ui::language_label("тест") == wxString::FromUTF8("тест"), "non-ASCII unknown label safe");

        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        const auto       prebuilt_root = ui::to_fs_path(executable.GetPath()) / "assets" / "i18n";
        if (ui::available_translations(prebuilt_root).size() != shipped_catalogs.size())
        {
            tests::skip("all prebuilt catalogs must be present next to test binary");
            return;
        }

        const auto ui_langs = ui::ui_languages(prebuilt_root);
        tests::expect(ui_langs.size() == shipped_catalogs.size() + 1, "ui_languages includes en + 13 shipped catalogs");
        for (size_t i = 1; i < ui_langs.size(); ++i)
        {
            tests::expect(ui_langs[i - 1].label.CmpNoCase(ui_langs[i].label) < 0,
                          "ui_languages must be sorted alphabetically by display label");
        }
        tests::expect(ui_langs.front().code == "be" && ui_langs[1].code == "zh_CN",
                      "Belarusian followed by Chinese (Simplified, China) in label sort");

        // Verify init_i18n loads hyphenated/mixed-case language codes identically to SettingsDialog.
        const auto pt = ui::init_i18n({.catalog_dir = prebuilt_root, .language = "pt-BR"});
        tests::expect(pt.app_catalog_loaded && wxGetTranslation("Settings", "litrealm") == wxString::FromUTF8("Configurações"),
                      "init_i18n accepts pt-BR");
        const auto zh = ui::init_i18n({.catalog_dir = prebuilt_root, .language = "zh-CN"});
        tests::expect(zh.app_catalog_loaded && wxGetTranslation("Settings", "litrealm") == wxString::FromUTF8("设置"),
                      "init_i18n accepts zh-CN");
        const auto pt_low = ui::init_i18n({.catalog_dir = prebuilt_root, .language = "pt_br"});
        tests::expect(pt_low.app_catalog_loaded && wxGetTranslation("Settings", "litrealm") == wxString::FromUTF8("Configurações"),
                      "init_i18n accepts pt_br");
        const auto en_up = ui::init_i18n({.catalog_dir = prebuilt_root, .language = "EN"});
        tests::expect(en_up.app_catalog_loaded && wxGetTranslation("Settings", "litrealm") == "Settings",
                      "init_i18n accepts EN");
    }};
}
