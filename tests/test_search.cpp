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
        tests::expect(collection.search("ab cd").empty(), "a short token rejects the whole query");
        tests::expect(collection.search("").empty(), "empty query returns empty");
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
}
