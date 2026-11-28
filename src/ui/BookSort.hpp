#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace ui
{
    bool book_less(const litrealm::book_item& lhs, const litrealm::book_item& rhs);
    void sort_books(std::vector<const litrealm::book_item*>& books);
    std::vector<const litrealm::book_item*> make_sorted_catalog(const litrealm::book_collection& collection);
}
