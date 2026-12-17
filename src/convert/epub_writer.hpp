#pragma once

#include "convert/fb2_parser.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <vector>

namespace litrealm::convert
{
    enum class epub_variant
    {
        epub2,
        epub3,
        kepub2,
        kepub3,
    };

    // Builds a complete OCF-compliant EPUB 2 / EPUB 3 / KEPUB / KEPUB 3 archive in memory.
    std::expected<std::vector<std::byte>, std::string> build_epub(const fb2_document& doc, epub_variant variant);
}
