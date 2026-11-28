#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace litrealm
{
    // Returns the decoded cover/image bytes, or an empty vector when the FB2 has no image.
    std::expected<std::vector<std::byte>, std::string> extract_cover(const book_collection& collection, const book_item& book);
}
