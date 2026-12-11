#include "pch.hpp"

#include "test_framework.hpp"

#include "ui/Format.hpp"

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
}
