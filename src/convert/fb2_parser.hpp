#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace litrealm::convert
{
    struct fb2_fallback_metadata
    {
        std::string              title;
        std::vector<std::string> authors;
        std::vector<std::string> genres;
        std::string              series;
        std::string              series_index;
        std::string              date;
        std::string              lang;
        std::string              id;
    };

    enum class inline_kind
    {
        text,
        strong,
        emphasis,
        strikethrough,
        sub,
        sup,
        code,
        style,
        link,
        image,
    };

    struct fb2_inline
    {
        inline_kind             kind{inline_kind::text};
        std::string             text; // For `text`
        std::string             href; // For `link` / `image`
        std::string             alt;  // For `image`
        std::string             id;
        std::vector<fb2_inline> children;
    };

    struct fb2_table_cell
    {
        bool                    is_header{};
        int                     colspan{1};
        int                     rowspan{1};
        std::string             id;
        std::vector<fb2_inline> inlines;
    };

    struct fb2_table_row
    {
        std::vector<fb2_table_cell> cells;
    };

    struct fb2_block;

    struct fb2_stanza
    {
        std::vector<fb2_block>               title;
        std::vector<fb2_block>               subtitles;
        std::vector<std::vector<fb2_inline>> lines; // <v> elements
    };

    enum class block_kind
    {
        paragraph,
        empty_line,
        subtitle,
        image,
        epigraph,
        cite,
        poem,
        table,
        text_author,
        date,
    };

    struct fb2_block
    {
        block_kind                 kind{block_kind::paragraph};
        std::string                id;
        std::vector<fb2_inline>    inlines;        // paragraph, subtitle, text_author, date
        std::string                href;           // image
        std::string                alt;            // image
        std::vector<fb2_block>     children;       // epigraph, cite
        std::vector<fb2_block>     poem_title;     // poem title / subtitle
        std::vector<fb2_block>     poem_epigraphs; // poem
        std::vector<fb2_stanza>    stanzas;        // poem
        std::vector<fb2_block>     poem_tail;      // poem text-author / date
        std::vector<fb2_table_row> rows;           // table
    };

    struct fb2_section
    {
        std::string              id;
        std::vector<std::string> title_lines;
        std::vector<fb2_block>   title_blocks;
        std::vector<fb2_block>   blocks;
        std::vector<fb2_section> subsections;
    };

    struct fb2_body
    {
        std::vector<std::string> title_lines;
        std::vector<fb2_block>   title_blocks;
        std::vector<fb2_block>   preamble; // body-level epigraphs / images
        std::vector<fb2_section> sections;
    };

    struct fb2_note
    {
        std::string            id;
        std::string            title;
        std::vector<fb2_block> blocks;
    };

    struct fb2_binary
    {
        std::string            id;
        std::string            media_type;
        std::string            filename; // Safe ASCII filename (e.g. img001.jpg)
        std::vector<std::byte> data;
    };

    struct fb2_metadata
    {
        std::string              title;
        std::vector<std::string> authors;
        std::vector<std::string> genres;
        std::string              series;
        std::string              series_index;
        std::string              lang;
        std::string              date;
        std::string              id;
        std::string              isbn;
        std::vector<std::string> cover_ids;
        std::vector<fb2_block>   annotation;
    };

    struct fb2_document
    {
        fb2_metadata                            meta;
        std::vector<fb2_body>                   bodies;
        std::vector<fb2_note>                   notes;
        std::unordered_map<std::string, size_t> note_index;
        std::vector<fb2_binary>                 binaries;
        std::unordered_map<std::string, size_t> binary_index;
        std::unordered_map<std::string, size_t> binary_index_ci;

        [[nodiscard]] const fb2_binary* find_binary(std::string_view href_or_id) const;
    };

    // Extracts plain UTF-8 text from inline runs (useful for TOC titles and headings).
    std::string plain_text_of(std::span<const fb2_inline> inlines);

    // Parses raw .fb2 or .fb2.zip bytes into an fb2_document (pure C++23, thread-safe).
    std::expected<fb2_document, std::string> parse_fb2(std::span<const std::byte>   raw_bytes,
                                                       const fb2_fallback_metadata& fallback = {});
}
