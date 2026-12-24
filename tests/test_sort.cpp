#include "pch.hpp"

#include "test_framework.hpp"

#include "ui/BookSort.hpp"
#include "ui/Theme.hpp"

namespace
{
    litrealm::book_item make_book(uint32_t id, std::string authors, std::string title)
    {
        litrealm::book_item book;

        book.unique_id = id;
        book.title     = std::move(title);

        // The same "last,first,middle" form the INPX parser reads.
        if (!authors.empty())
        {
            book.authors.emplace_back(std::string_view{authors}, ',');
        }

        return book;
    }

    void add_book(litrealm::book_collection& collection, litrealm::book_item book)
    {
        const auto id     = book.unique_id;
        const auto result = collection.emplace(std::move(book));

        tests::expect(result.has_value(), std::format("add book {}", id));
    }

    std::string join_ids(const std::vector<uint32_t>& ids)
    {
        std::string text;

        for (const auto id : ids)
        {
            if (!text.empty())
            {
                text += ", ";
            }

            text += std::to_string(id);
        }

        return text;
    }

    void expect_order(const litrealm::book_collection& collection,
                      const std::vector<uint32_t>&    expected,
                      std::string_view                what)
    {
        std::vector<uint32_t> actual;

        for (const auto* book : ui::make_sorted_catalog(collection))
        {
            actual.push_back(book->unique_id);
        }

        tests::expect(actual == expected,
                      std::format("{}: expected [{}], got [{}]", what, join_ids(expected), join_ids(actual)));
    }
}

namespace
{
    tests::test_adder sort_alphabet{"sort.alphabet", []
    {
        litrealm::book_collection collection;

        add_book(collection, make_book(1, "Ёлкин,Пётр,", "Ёлка"));
        add_book(collection, make_book(2, "Егоров,Иван,", "Егоров"));
        add_book(collection, make_book(3, "Жуков,Юрий,", "Жуков"));
        add_book(collection, make_book(4, "абрамов,сергей,", "Абрамов"));
        add_book(collection, make_book(5, "Пушкин,Александр,", "Онегин"));
        add_book(collection, make_book(6, "пушкин,александр,", "Онегин"));

        // "Ё" sorts next to "Е" instead of before "А", and the case of the name does not split it.
        expect_order(collection, {4, 2, 1, 3, 5, 6}, "alphabetical order with ё and case folding");
    }};

    tests::test_adder sort_without_authors{"sort.without_authors", []
    {
        litrealm::book_collection collection;

        add_book(collection, make_book(11, "", "Анонимная книга"));
        add_book(collection, make_book(12, "", "Без автора"));
        add_book(collection, make_book(13, "Иванов,Иван,", "Книга"));

        // Books without an author come first and are ordered by title.
        expect_order(collection, {11, 12, 13}, "books without an author sort first by title");
    }};

    tests::test_adder sort_ties{"sort.ties", []
    {
        litrealm::book_collection collection;

        add_book(collection, make_book(21, "Бронте,Шарлотта,", "Джейн Эйр"));
        add_book(collection, make_book(22, "Бронте,Шарлотта,", "Джейн Эйр"));
        add_book(collection, make_book(23, "Бронте,Шарлотта,", "Джейн Эйр"));

        // Identical keys keep a stable order through the book id.
        expect_order(collection, {21, 22, 23}, "identical books are ordered by id");
    }};

    tests::test_adder sort_by_title{"sort.by_title", []
    {
        litrealm::book_collection collection;

        add_book(collection, make_book(31, "Иванов,Иван,", "Яблоко"));
        add_book(collection, make_book(32, "Иванов,Иван,", "Ёж"));
        add_book(collection, make_book(33, "Иванов,Иван,", "Дом"));

        expect_order(collection, {33, 32, 31}, "titles of one author sort with ё folded");
    }};

    tests::test_adder sort_empty_author_fields{"sort.empty_author_fields", []
    {
        litrealm::book_collection collection;

        litrealm::book_item anonymous = make_book(51, "", "Без автора");
        litrealm::book_item empty     = make_book(52, "", "Анонимная книга");

        // The same "no author" state written two ways must order by title.
        empty.authors.emplace_back("", ',');

        add_book(collection, std::move(anonymous));
        add_book(collection, std::move(empty));

        expect_order(collection, {52, 51}, "an empty author record orders like a missing one");
    }};

    tests::test_adder sort_search_results{"sort.search_results", []
    {
        std::vector<const litrealm::book_item*> books;

        litrealm::book_item ёлкин = make_book(41, "Ёлкин,Пётр,", "Ёлка");
        litrealm::book_item егоров = make_book(42, "Егоров,Иван,", "Егоров");

        books.push_back(&ёлкин);
        books.push_back(&егоров);

        ui::sort_books(books);

        tests::expect(books.size() == 2 && books[0]->unique_id == 42 && books[1]->unique_id == 41,
                      "search results use the same order");
    }};

    tests::test_adder sort_all_columns{"sort.all_columns", []
    {
        litrealm::book_item b1 = make_book(101, "Иванов,Иван,", "Альфа");
        b1.series.name           = "Хроники";
        b1.series.num_in_series  = 2;
        b1.date                  = litrealm::book_date{"2010-01-01"};
        b1.lang                  = "ru";
        b1.file.size             = 500;

        litrealm::book_item b2 = make_book(102, "Петров,Пётр,", "Бета");
        b2.series.name           = "Хроники";
        b2.series.num_in_series  = 1;
        b2.date                  = litrealm::book_date{"1995-06-15"};
        b2.lang                  = "en";
        b2.file.size             = 2000;

        litrealm::book_item b3 = make_book(103, "Абрамов,Антон,", "Гамма");
        b3.lang                  = "";
        b3.file.size             = 1000;

        std::vector<const litrealm::book_item*> books{&b1, &b2, &b3};

        // Year ASC: 1995, 2010, missing date last.
        ui::sort_books(books, {.column = ui::sort_column::year, .ascending = true});
        tests::expect(books[0]->unique_id == 102 && books[1]->unique_id == 101 && books[2]->unique_id == 103,
                      "year ASC puts missing dates last");

        // Year DESC: 2010, 1995, missing date still last.
        ui::sort_books(books, {.column = ui::sort_column::year, .ascending = false});
        tests::expect(books[0]->unique_id == 101 && books[1]->unique_id == 102 && books[2]->unique_id == 103,
                      "year DESC keeps missing dates last");

        // Size DESC: 2000, 1000, 500.
        ui::sort_books(books, {.column = ui::sort_column::size, .ascending = false});
        tests::expect(books[0]->unique_id == 102 && books[1]->unique_id == 103 && books[2]->unique_id == 101,
                      "size DESC orders by byte count");

        // Series ASC: Хроники #1, Хроники #2, empty series last.
        ui::sort_books(books, {.column = ui::sort_column::series, .ascending = true});
        tests::expect(books[0]->unique_id == 102 && books[1]->unique_id == 101 && books[2]->unique_id == 103,
                      "series ASC orders by name then num_in_series, empty last");

        // Title DESC: Гамма, Бета, Альфа.
        ui::sort_books(books, {.column = ui::sort_column::title, .ascending = false});
        tests::expect(books[0]->unique_id == 103 && books[1]->unique_id == 102 && books[2]->unique_id == 101,
                      "title DESC reverses alphabetical order");

        // Lang ASC: en, ru, empty last.
        ui::sort_books(books, {.column = ui::sort_column::lang, .ascending = true});
        tests::expect(books[0]->unique_id == 102 && books[1]->unique_id == 101 && books[2]->unique_id == 103,
                      "lang ASC puts empty lang last");

        // Rating, format, genre, and date columns.
        b1.rate     = 3;
        b1.file.ext = ".fb2";
        b1.genres   = {"sf_fantasy"};
        b2.rate     = 5;
        b2.file.ext = "epub";
        b2.genres   = {"det_classic"};
        b3.rate     = -1;
        b3.file.ext = "";
        b3.genres.clear();

        ui::sort_books(books, {.column = ui::sort_column::rating, .ascending = false});
        tests::expect(books[0]->unique_id == 102 && books[1]->unique_id == 101 && books[2]->unique_id == 103,
                      "rating DESC puts highest first and unrated last");

        ui::sort_books(books, {.column = ui::sort_column::rating, .ascending = true});
        tests::expect(books[0]->unique_id == 101 && books[1]->unique_id == 102 && books[2]->unique_id == 103,
                      "rating ASC puts lowest rated first and unrated still last");

        ui::sort_books(books, {.column = ui::sort_column::format, .ascending = true});
        tests::expect(books[0]->unique_id == 102 && books[1]->unique_id == 101 && books[2]->unique_id == 103,
                      "format ASC orders epub before fb2 and empty last");

        ui::genre_label_map labels{
            {"sf_fantasy", "Альфа-фэнтези"},
            {"det_classic", "Явный детектив"},
        };
        ui::sort_books(books, {.column = ui::sort_column::genre, .ascending = true}, nullptr, &labels);
        tests::expect(books[0]->unique_id == 101 && books[1]->unique_id == 102 && books[2]->unique_id == 103,
                      "genre ASC uses localized label map and puts empty genre last");

        ui::sort_books(books, {.column = ui::sort_column::date, .ascending = true});
        tests::expect(books[0]->unique_id == 102 && books[1]->unique_id == 101 && books[2]->unique_id == 103,
                      "date ASC orders by full date and puts missing date last");
    }};

    tests::test_adder column_shares_v2{"ui.column_shares_v2", []
    {
        const std::array<int, 3> a3{300, 300, 400};
        const auto               norm = ui::normalize_column_shares_vec(a3);
        tests::expect(norm.size() == 3 && norm[0] + norm[1] + norm[2] == ui::column_shares_total,
                      "normalize_column_shares_vec preserves sum == 1000");

        const std::array<int, 2> a2{100, 100};
        const auto               scaled = ui::normalize_column_shares_vec(a2);
        tests::expect(scaled.size() == 2 && scaled[0] == 500 && scaled[1] == 500,
                      "normalize_column_shares_vec rescales to 1000");

        const std::array<int, 10> orig{180, 220, 140, 60, 50, 70, 60, 70, 80, 70};
        const auto                formatted = ui::format_column_shares_v2(orig);
        const auto                parsed    = ui::parse_column_shares_v2(formatted);
        tests::expect(parsed.has_value() && *parsed == orig,
                      "format/parse_column_shares_v2 round-trips all 10 columns");

        const auto bad = ui::parse_column_shares_v2("100,200");
        tests::expect(!bad.has_value(), "wrong column count returns nullopt");
    }};
}
