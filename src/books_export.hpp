#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "inpx/zip_reader.hpp"

namespace litrealm
{
    inline constexpr std::string_view default_filename_template = "{author}-{title}-{libid}";

    enum class export_format
    {
        original,
        fb2_zip,
        epub2,
        epub3,
        kepub2,
        kepub3,
        txt,
        markdown,
    };

    struct export_format_info
    {
        export_format    format;
        std::string_view key;
        std::string_view extension; // Empty for `original` (uses source extension).
        std::string_view label;     // Translatable label (wxTRANSLATE).
    };

    enum class export_compatibility
    {
        passthrough,
        convert_fb2,
        unsupported,
    };

    struct filename_variable
    {
        std::string_view name;
        std::string_view description;
    };

    std::span<const export_format_info> export_formats();
    export_format                       parse_export_format(std::string_view key) noexcept;
    std::string_view                    export_format_key(export_format format) noexcept;

    export_compatibility classify_export(const book_item& book, export_format format);

    std::span<const filename_variable> filename_variables();

    std::expected<void, std::string> validate_filename_template(std::string_view filename_template);

    // Returns the sanitized file name including the extension for the requested export format.
    // Fails if `filename_template` is invalid or `classify_export(book, format) == unsupported`.
    std::expected<std::string, std::string> make_export_filename(
        const book_item& book,
        std::string_view filename_template = default_filename_template,
        export_format    format            = export_format::original);

    struct export_archive_cache
    {
        std::filesystem::path archive_path;
        zip_reader            reader;
    };

    std::expected<std::filesystem::path, std::string> export_book(
        const book_collection&       collection,
        const book_item&             book,
        const std::filesystem::path& output_dir,
        std::string_view             filename_template = default_filename_template,
        export_format                format            = export_format::original,
        export_archive_cache*        archive_cache     = nullptr);
}
