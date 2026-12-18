#include "pch.hpp"

#include "test_framework.hpp"

#include "ui/Format.hpp"
#include "ui/Theme.hpp"

#include <wx/init.h>

namespace
{
    litrealm::book_item make_book(uint32_t id, std::string authors, std::string title)
    {
        litrealm::book_item book;

        book.unique_id = id;
        book.title     = std::move(title);

        if (!authors.empty())
        {
            book.authors.emplace_back(std::string_view{authors}, ',');
        }

        return book;
    }
}

namespace
{
    tests::test_adder format_authors{"format.authors", []
    {
        wxInitializer initializer;
        const bool    initialized = initializer.IsOk();

        tests::expect(initialized, "wxWidgets must initialize for the format tests");

        if (!initialized)
        {
            return;
        }

        auto book = make_book(1, "Иванов,Иван,Иванович", "Книга");
        book.authors.emplace_back("Петров,Пётр", ',');

        tests::expect(ui::format_authors(book, false) == wxString::FromUTF8("Иванов Иван Иванович, Петров Пётр"),
                      "every author is listed in full form");
        tests::expect(ui::format_authors(book, true) == wxString::FromUTF8("Иванов Иван Иванович +1"),
                      "short form counts the remaining authors");

        const auto anonymous = make_book(2, "", "Книга");

        tests::expect(ui::format_authors(anonymous, true) == "Unknown author", "a book without authors has a placeholder");
    }};

    tests::test_adder format_series{"format.series", []
    {
        wxInitializer initializer;
        const bool    initialized = initializer.IsOk();

        tests::expect(initialized, "wxWidgets must initialize for the format tests");

        if (!initialized)
        {
            return;
        }

        litrealm::book_item book = make_book(3, "Иванов,Иван,", "Книга");

        tests::expect(ui::format_series(book).empty(), "a book outside a series has no series text");

        book.series.name           = "Серия";
        book.series.num_in_series = 2;

        tests::expect(ui::format_series(book) == wxString::FromUTF8("Серия #2"), "series text with the book number");
    }};

    tests::test_adder format_date{"format.date", []
    {
        wxInitializer initializer;
        const bool    initialized = initializer.IsOk();

        tests::expect(initialized, "wxWidgets must initialize for the format tests");

        if (!initialized)
        {
            return;
        }

        litrealm::book_item book = make_book(4, "Иванов,Иван,", "Книга");

        tests::expect(ui::format_date(book).empty(), "an unknown date stays empty");
        tests::expect(ui::format_year(book).empty(), "an unknown year stays empty");

        book.date = litrealm::book_date{"2008-07-05"};

        tests::expect(ui::format_date(book) == "2008-07-05", "the date is padded");
        tests::expect(ui::format_year(book) == "2008", "the year is shown alone");
    }};

    tests::test_adder format_size{"format.size", []
    {
        wxInitializer initializer;
        const bool    initialized = initializer.IsOk();

        tests::expect(initialized, "wxWidgets must initialize for the format tests");

        if (!initialized)
        {
            return;
        }

        tests::expect(ui::format_size(0) == "0 B", "zero bytes");
        tests::expect(ui::format_size(1023) == "1023 B", "bytes below one kilobyte");
        tests::expect(ui::format_size(1024) == "1.0 KB", "one kilobyte");
        tests::expect(ui::format_size(1536) == "1.5 KB", "kilobytes keep one decimal");
        tests::expect(ui::format_size(1024 * 1024) == "1.0 MB", "one megabyte");
        tests::expect(ui::format_count(0) == "0", "zero books");
        tests::expect(ui::format_count(999) == "999", "books below a thousand");
    }};

    tests::test_adder format_html{"format.html_escape", []
    {
        wxInitializer initializer;
        const bool    initialized = initializer.IsOk();

        tests::expect(initialized, "wxWidgets must initialize for the format tests");

        if (!initialized)
        {
            return;
        }

        tests::expect(ui::html_escape(R"(<a href="x">'&'</a>)") == "&lt;a href=&quot;x&quot;&gt;&#39;&amp;&#39;&lt;/a&gt;",
                      "markup characters are escaped");
        tests::expect(ui::from_utf8("Привет") == wxString::FromUTF8("Привет"), "UTF-8 text survives the conversion");
        const wxString lossy = ui::from_utf8("Иван\xFF Книга");
        tests::expect(!lossy.empty() && lossy.Contains(wxString::FromUTF8("Книга")),
                      "invalid UTF-8 byte falls back to lossy decoding instead of empty string");
    }};

    tests::test_adder format_gui_helpers{"format.gui_helpers", []
    {
        wxInitializer initializer;
        tests::expect(initializer.IsOk(), "wxWidgets must initialize for GUI helper tests");
        if (!initializer.IsOk())
        {
            return;
        }

        // Keywords splitting across comma and semicolon with whitespace trimming.
        const std::vector<std::string> raw_kw{"интриги,сражения;  магия , ; ", "герои"};
        const auto                     kws = ui::split_keywords(raw_kw);
        tests::expect(kws.size() == 4, "4 trimmed keywords extracted");
        if (kws.size() == 4)
        {
            tests::expect(kws[0] == "интриги" && kws[1] == "сражения" && kws[2] == "магия" && kws[3] == "герои",
                          "keywords split cleanly on comma and semicolon");
        }

        // Short format labels.
        tests::expect(ui::short_export_format_label(litrealm::export_format::epub3) == "EPUB 3", "epub3 short label");
        tests::expect(ui::short_export_format_label(litrealm::export_format::kepub3) == "KEPUB 3", "kepub3 short label");
        tests::expect(ui::short_export_format_label(litrealm::export_format::markdown) == "Markdown", "markdown short label");

        // Theme mode parsing/resolution & Variant A palettes.
        tests::expect(ui::parse_theme_mode("LIGHT") == ui::theme_mode::light, "parse light");
        tests::expect(ui::parse_theme_mode("dark") == ui::theme_mode::dark, "parse dark");
        tests::expect(ui::parse_theme_mode("unknown") == ui::theme_mode::system, "unknown falls back to system");
        tests::expect(!ui::resolve_is_dark(ui::theme_mode::light, true), "light overrides dark system");
        tests::expect(ui::resolve_is_dark(ui::theme_mode::dark, false), "dark overrides light system");
        tests::expect(ui::resolve_is_dark(ui::theme_mode::system, true), "system follows dark");
        tests::expect(!ui::resolve_is_dark(ui::theme_mode::system, false), "system follows light");

        const auto light = ui::make_theme_palette(false);
        const auto dark  = ui::make_theme_palette(true);
        tests::expect(!light.is_dark && light.inspector_bg.GetLuminance() > 0.7 && light.inspector_text.GetLuminance() < 0.3,
                      "light palette has high-contrast warm paper surface");
        tests::expect(dark.is_dark && dark.inspector_bg.GetLuminance() < 0.25 && dark.inspector_text.GetLuminance() > 0.7,
                      "dark palette has high-contrast deep slate surface");

        // Double-click action and filter mode / legacy show_deleted migration.
        tests::expect(ui::parse_double_click_action("open") == ui::double_click_action::open, "parse open");
        tests::expect(ui::parse_double_click_action("other") == ui::double_click_action::save, "default save");

        tests::expect(ui::migrate_legacy_book_filter(false, "deleted") == ui::book_filter_mode::active,
                      "legacy show_deleted=0 forces active even when stale book_filter=deleted");
        tests::expect(ui::migrate_legacy_book_filter(true, "deleted") == ui::book_filter_mode::deleted,
                      "legacy show_deleted=1 preserves book_filter=deleted");
        tests::expect(ui::migrate_legacy_book_filter(true, "") == ui::book_filter_mode::all,
                      "legacy show_deleted=1 with empty filter becomes all");
        tests::expect(ui::migrate_legacy_book_filter(std::nullopt, "all") == ui::book_filter_mode::all,
                      "migrated config respects book_filter directly");

        // Column shares parsing, clamping, formatting.
        const auto parsed_shares = ui::parse_column_shares("200,400,200,50,50,100");
        tests::expect(parsed_shares.has_value(), "valid column shares parsed");
        if (parsed_shares)
        {
            const int sum = (*parsed_shares)[0] + (*parsed_shares)[1] + (*parsed_shares)[2]
                            + (*parsed_shares)[3] + (*parsed_shares)[4] + (*parsed_shares)[5];
            tests::expect(sum == ui::column_shares_total, "normalized shares sum to 1000");
            tests::expect(ui::format_column_shares(*parsed_shares) == "200,400,200,50,50,100", "roundtrip formatted shares");
        }
        const auto clamped = ui::normalize_column_shares(std::array<int, 6>{1, 1, 900, 1, 1, 1});
        tests::expect(clamped[0] >= ui::min_column_share && clamped[5] >= ui::min_column_share, "tiny shares clamped to min");
        tests::expect(!ui::parse_column_shares("100,200").has_value(), "wrong column count rejected");
        tests::expect(!ui::parse_column_shares("100,abc,100,100,100,100").has_value(), "non-numeric share rejected");
        const auto huge_shares = ui::parse_column_shares("2000000000,2000000000,100,100,100,100");
        tests::expect(huge_shares.has_value(), "large positive column shares do not overflow");
        if (huge_shares)
        {
            const int sum = (*huge_shares)[0] + (*huge_shares)[1] + (*huge_shares)[2]
                            + (*huge_shares)[3] + (*huge_shares)[4] + (*huge_shares)[5];
            tests::expect(sum == ui::column_shares_total, "large shares normalize cleanly to 1000");
        }

        // Recent library labels including root-level paths.
        tests::expect(ui::format_recent_library_label(std::filesystem::path{"/home/user/books/flibusta.inpx"}) == "flibusta.inpx (books)",
                      "nested recent library label");
        tests::expect(ui::format_recent_library_label(std::filesystem::path{"/flibusta.inpx"}) == "flibusta.inpx (/)",
                      "root recent library label falls back to parent_path");
    }};
}
