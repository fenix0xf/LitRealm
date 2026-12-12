#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace ui
{
    enum class sort_column : int
    {
        author = 0,
        title  = 1,
        series = 2,
        year   = 3,
        lang   = 4,
        size   = 5,
    };

    struct sort_spec
    {
        sort_column column{sort_column::author};
        bool        ascending{true};

        bool operator==(const sort_spec&) const = default;
    };

    void sort_books(std::vector<const litrealm::book_item*>& books,
                    sort_spec                                spec   = {},
                    const std::atomic<bool>*                 cancel = nullptr);
    std::vector<const litrealm::book_item*> make_sorted_catalog(const litrealm::book_collection& collection,
                                                                sort_spec                        spec   = {},
                                                                const std::atomic<bool>*         cancel = nullptr);
}
