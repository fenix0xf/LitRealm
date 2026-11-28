#include "pch.hpp"

#include "ui/BookSort.hpp"

namespace ui
{
    namespace
    {
        std::string_view last_name(const litrealm::book_item& book)
        {
            return book.authors.empty() ? std::string_view{} : std::string_view{book.authors.front().last_name};
        }

        std::string_view first_name(const litrealm::book_item& book)
        {
            return book.authors.empty() ? std::string_view{} : std::string_view{book.authors.front().first_name};
        }

        std::string_view middle_name(const litrealm::book_item& book)
        {
            return book.authors.empty() ? std::string_view{} : std::string_view{book.authors.front().middle_name};
        }
    }

    bool book_less(const litrealm::book_item& lhs, const litrealm::book_item& rhs)
    {
        if (const auto lhs_last = last_name(lhs), rhs_last = last_name(rhs); lhs_last != rhs_last)
        {
            return lhs_last < rhs_last;
        }

        if (const auto lhs_first = first_name(lhs), rhs_first = first_name(rhs); lhs_first != rhs_first)
        {
            return lhs_first < rhs_first;
        }

        if (const auto lhs_middle = middle_name(lhs), rhs_middle = middle_name(rhs); lhs_middle != rhs_middle)
        {
            return lhs_middle < rhs_middle;
        }

        if (lhs.title != rhs.title)
        {
            return lhs.title < rhs.title;
        }

        return lhs.unique_id < rhs.unique_id;
    }

    void sort_books(std::vector<const litrealm::book_item*>& books)
    {
        std::ranges::sort(books, [](const auto* lhs, const auto* rhs) { return book_less(*lhs, *rhs); });
    }

    std::vector<const litrealm::book_item*> make_sorted_catalog(const litrealm::book_collection& collection)
    {
        std::vector<const litrealm::book_item*> catalog;
        catalog.reserve(collection.data.size());

        for (const auto& entry : collection.data)
        {
            catalog.push_back(&entry.second);
        }

        sort_books(catalog);
        return catalog;
    }
}
