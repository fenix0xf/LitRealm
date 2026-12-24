#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_export.hpp"

namespace litrealm
{
    struct book_preview
    {
        std::vector<std::byte> cover_bytes;
        std::string            cover_error;
        std::string            annotation_html;
    };

    // Extracts cover bytes and sanitized HTML annotation in a single pass over the FB2 XML.
    std::expected<book_preview, std::string> extract_preview(const book_collection& collection,
                                                             const book_item&       book,
                                                             export_archive_cache*  archive_cache = nullptr,
                                                             const std::atomic<bool>* cancel      = nullptr);

    // Cover-only fast path (skips annotation HTML parsing and reuses optional archive_cache).
    // Returns the decoded cover/image bytes, or an empty vector when the FB2 has no image.
    std::expected<std::vector<std::byte>, std::string> extract_cover(const book_collection& collection,
                                                                     const book_item&       book,
                                                                     export_archive_cache*  archive_cache = nullptr,
                                                                     const std::atomic<bool>* cancel      = nullptr);
}
