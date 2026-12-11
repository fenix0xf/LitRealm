#include "pch.hpp"

#include "test_framework.hpp"

#include "books_common.hpp"

namespace
{
    litrealm::book_item make_book(uint32_t id, std::string author, std::string title, bool is_deleted = false)
    {
        litrealm::book_item book;

        book.unique_id  = id;
        book.title      = std::move(title);
        book.is_deleted = is_deleted;

        if (!author.empty())
        {
            book.authors.emplace_back(std::string_view{author}, ',');
        }

        return book;
    }

    void add_book(litrealm::book_collection& collection, litrealm::book_item book)
    {
        const auto id     = book.unique_id;
        const auto result = collection.emplace(std::move(book));

        tests::expect(result.has_value(), std::format("add book {}", id));
    }

    bool contains(const litrealm::book_collection::books& books, uint32_t id)
    {
        return std::ranges::any_of(books, [id](const auto& book) { return book.get().unique_id == id; });
    }

    tests::test_adder search_multi_token{"search.multi_token", []
    {
        litrealm::book_collection collection;

        add_book(collection, make_book(1, "Пушкин,Александр,Сергеевич:", "Евгений Онегин"));
        add_book(collection, make_book(2, "Лермонтов,Михаил,Юрьевич:", "Онегин"));
        add_book(collection, make_book(3, "Пушкин,Александр,Сергеевич:", "Дубровский"));

        const auto forward = collection.search("Пушкин Онегин");

        tests::expect(forward.size() == 1 && contains(forward, 1), "tokens in author-title order must find book 1");

        const auto reverse = collection.search("Онегин Пушкин");

        tests::expect(reverse.size() == 1 && contains(reverse, 1), "token order must not matter");

        tests::expect(collection.search("Пушкин Лермонтов").empty(), "tokens found in different books must not match");

        const auto title = collection.search("Онегин");

        tests::expect(title.size() == 2 && contains(title, 1) && contains(title, 2), "single token finds both books");
    }};

    tests::test_adder search_filters{"search.filters", []
    {
        litrealm::book_collection collection;

        add_book(collection, make_book(10, "Иванов,Иван,Иванович:", "Удалённая", false));
        add_book(collection, make_book(11, "Петров,Пётр,Петрович:", "Удалённая", true));

        const auto active = collection.search("Удалённая");

        tests::expect(active.size() == 1 && contains(active, 10), "default search returns only active books");

        const auto explicit_active = collection.search("Удалённая", {.filter = litrealm::books_filter::active});

        tests::expect(explicit_active.size() == 1 && contains(explicit_active, 10), "active filter returns only active books");

        const auto all = collection.search("Удалённая", {.filter = litrealm::books_filter::all});

        tests::expect(all.size() == 2 && contains(all, 10) && contains(all, 11), "all filter returns active and deleted books");

        const auto deleted = collection.search("Удалённая", {.filter = litrealm::books_filter::deleted});

        tests::expect(deleted.size() == 1 && contains(deleted, 11), "deleted filter returns only deleted books");
    }};

    tests::test_adder search_short_tokens{"search.short_tokens", []
    {
        litrealm::book_collection collection;

        add_book(collection, make_book(20, "Иванов,Иван,Иванович:", "abcdef"));

        tests::expect(collection.search("abc").size() == 1, "three-character token is accepted");

        tests::expect(collection.search("ab").empty(), "two-character query returns empty");
        tests::expect(collection.search("ab cd").empty(), "a query with only short tokens returns empty");
        tests::expect(collection.search("abc ab").size() == 1, "short tokens are ignored when a usable token exists");
        tests::expect(collection.search("").empty(), "empty query returns empty");
    }};


    tests::test_adder search_diacritics{"search.diacritics", []
    {
        litrealm::book_collection collection;

        add_book(collection, make_book(40, "Лукьяненко,Сергей,", "Звёзды — холодные игрушки"));
        add_book(collection, make_book(41, "Бронте,Шарлотта,", "Brontë"));

        const auto normalized = litrealm::book_index::normalize("Звёзды — холодные игрушки");
        const auto tokens     = litrealm::book_index::search_tokens(normalized);

        tests::expect(tokens.size() == 3, "punctuation and whitespace split the query into words");
        tests::expect(tokens[0] == "звезды" && tokens[1] == "холодные" && tokens[2] == "игрушки", "normalized tokens");

        tests::expect(litrealm::book_index::normalize("Звёзды") == "звезды", "yo folds to ye");
        tests::expect(litrealm::book_index::normalize("Й") == "и", "short i folds to i");
        tests::expect(litrealm::book_index::normalize("Brontë") == "bronte", "latin diacritics are stripped");

        for (auto query : {"звезды холодные игрушки", "Звёзды — холодные игрушки", "Лукьяненко С.", "звезды-холодные"})
        {
            const auto found = collection.search(query, {.filter = litrealm::books_filter::all});
            tests::expect(contains(found, 40), std::format("query \"{}\" finds the book", query));
        }

        tests::expect(contains(collection.search("Bronte"), 41), "accent-insensitive search finds Bronte");
    }};

    tests::test_adder search_long_decomposition{"search.long_decomposition", []
    {
        // U+FDFA expands to 18 codepoints, more than the 8-codepoint buffer the index used before.
        const auto expanded = litrealm::book_index::normalize("\uFDFA");

        tests::expect(expanded == "صلى الله عليه وسلم", "a long compatibility decomposition is kept in full");
        tests::expect(litrealm::book_index::codepoint_count(expanded) == 18, "all decomposed codepoints are emitted");

        litrealm::book_collection collection;

        add_book(collection, make_book(42, "Автор,Имя,", "Книга \uFDFA"));

        const auto found = collection.search("صلى الله عليه وسلم", {.filter = litrealm::books_filter::all});

        tests::expect(contains(found, 42), "search finds a book by the decomposed form of a ligature");
    }};

    tests::test_adder search_cancel{"search.cancel", []
    {
        litrealm::book_collection collection;

        add_book(collection, make_book(30, "Иванов,Иван,Иванович:", "Отменяемая книга"));

        std::atomic<bool> cancel{true};

        const auto result = collection.search("Отменяемая", {.cancel = &cancel});

        tests::expect(result.empty(), "cancelled search returns no books");

        cancel = false;

        const auto after = collection.search("Отменяемая", {.cancel = &cancel});

        tests::expect(after.size() == 1, "search works after cancellation is cleared");
    }};

    tests::test_adder search_invalid_utf8{"search.invalid_utf8", []
    {
        litrealm::book_collection collection;

        add_book(collection, make_book(50, "Иван\xFF,Петр,", "Галактика"));

        const auto found = collection.search("Галактика", {.filter = litrealm::books_filter::all});

        tests::expect(contains(found, 50), "invalid UTF-8 byte in author does not hide the book title from search");
    }};
}
