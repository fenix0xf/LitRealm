#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace ui
{
    void sort_books(std::vector<const litrealm::book_item*>& books, const std::atomic<bool>* cancel = nullptr);
    std::vector<const litrealm::book_item*> make_sorted_catalog(const litrealm::book_collection& collection,
                                                                const std::atomic<bool>*         cancel = nullptr);
}
