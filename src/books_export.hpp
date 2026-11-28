#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace litrealm
{
    inline constexpr std::string_view default_filename_template = "{author}-{title}-{libid}";

    struct filename_variable
    {
        std::string_view name;
        std::string_view description;
    };

    std::span<const filename_variable> filename_variables();

    std::expected<void, std::string> validate_filename_template(std::string_view filename_template);

    // Returns the sanitized file name including the extension from the book file.
    std::expected<std::string, std::string> make_export_filename(
        const book_item& book,
        std::string_view filename_template = default_filename_template);

    std::expected<std::filesystem::path, std::string> export_book(
        const book_collection&       collection,
        const book_item&             book,
        const std::filesystem::path& output_dir,
        std::string_view             filename_template = default_filename_template);
}
