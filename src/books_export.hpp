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

    enum class conflict_policy
    {
        skip,
        overwrite,
        auto_rename,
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

    struct export_options
    {
        std::string_view filename_template{default_filename_template};
        export_format    format{export_format::original};
        bool             transliterate{};
    };

    std::span<const export_format_info> export_formats();
    export_format                       parse_export_format(std::string_view key) noexcept;
    std::string_view                    export_format_key(export_format format) noexcept;

    conflict_policy  parse_conflict_policy(std::string_view key) noexcept;
    std::string_view conflict_policy_key(conflict_policy policy) noexcept;

    export_compatibility classify_export(const book_item& book, export_format format);

    // Returns the normalized target extension (without leading dot), e.g. "fb2", "fb2.zip", "kepub.epub".
    std::string resolve_export_extension(const book_item& book, export_format format);

    // Transliterates Cyrillic (RU/UK/BE) and folds Latin diacritics to ASCII.
    std::string transliterate_to_latin(std::string_view utf8);

    std::span<const filename_variable> filename_variables();

    std::expected<void, std::string> validate_filename_template(std::string_view filename_template);

    // Returns the sanitized relative path (POSIX '/' separators) including the target extension.
    // Fails if `filename_template` is invalid or `classify_export(book, format) == unsupported`.
    std::expected<std::string, std::string> make_export_filename(
        const book_item& book,
        std::string_view filename_template = default_filename_template,
        export_format    format            = export_format::original);

    std::expected<std::string, std::string> make_export_filename(
        const book_item&      book,
        const export_options& options);

    // Appends ` (<counter>)` to the basename stem before the full compound extension (e.g. `.fb2.zip`, `.kepub.epub`).
    std::string append_filename_suffix(std::string_view relative_path,
                                       std::string_view extension,
                                       size_t           counter);

    struct export_archive_cache
    {
        std::filesystem::path archive_path;
        zip_reader            reader;

        void clear()
        {
            reader.close();
            archive_path.clear();
        }
    };

    // Renders the exported/converted book bytes completely in memory (zero temp disk files).
    // If `max_bytes > 0`, rejects source/output larger than `max_bytes`.
    std::expected<std::vector<std::byte>, std::string> render_book_bytes(
        const book_collection& collection,
        const book_item&       book,
        export_format          format,
        std::string_view       inner_stem    = {},
        export_archive_cache*  archive_cache = nullptr,
        size_t                 max_bytes     = 0,
        const std::atomic<bool>* cancel      = nullptr);

    // Writes rendered book bytes atomically to an explicit resolved target path (creating parent directories).
    std::expected<std::filesystem::path, std::string> export_book_to_path(
        const book_collection&       collection,
        const book_item&             book,
        const std::filesystem::path& target_path,
        export_format                format        = export_format::original,
        export_archive_cache*        archive_cache = nullptr,
        const std::atomic<bool>*     cancel        = nullptr);

    std::expected<std::filesystem::path, std::string> export_book(
        const book_collection&       collection,
        const book_item&             book,
        const std::filesystem::path& output_dir,
        std::string_view             filename_template = default_filename_template,
        export_format                format            = export_format::original,
        export_archive_cache*        archive_cache     = nullptr);

    std::expected<std::filesystem::path, std::string> export_book(
        const book_collection&       collection,
        const book_item&             book,
        const std::filesystem::path& output_dir,
        const export_options&        options,
        export_archive_cache*        archive_cache = nullptr);
}
