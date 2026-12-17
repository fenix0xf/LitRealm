#pragma once

#include "convert/fb2_parser.hpp"

#include <string>

namespace litrealm::convert
{
    // Renders an fb2_document to UTF-8 plain text.
    std::string render_txt(const fb2_document& doc);

    // Renders an fb2_document to UTF-8 Markdown with YAML front matter, GFM tables, and footnotes.
    std::string render_markdown(const fb2_document& doc);
}
