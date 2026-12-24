#pragma once

#include "pch.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ui
{
    struct genre_group_entry
    {
        std::string_view id;
        std::string_view label_msgid;
    };

    struct genre_entry
    {
        std::string_view code;
        std::string_view group_id;
        std::string_view label_msgid;
    };

    // Thread-safe pure C++ accessors (no wxTranslations calls).
    [[nodiscard]] std::span<const genre_group_entry> all_genre_groups() noexcept;
    [[nodiscard]] std::span<const genre_entry>       all_genres() noexcept;
    [[nodiscard]] std::optional<genre_entry>         lookup_genre(std::string_view code) noexcept;
    [[nodiscard]] std::string_view                   genre_group_for(std::string_view code) noexcept;
    [[nodiscard]] std::optional<genre_group_entry>   lookup_genre_group(std::string_view group_id) noexcept;

    // UI-thread helpers returning localized display strings via wxGetTranslation().
    // Unknown codes fall back to the trimmed raw code.
    [[nodiscard]] wxString genre_display_label(std::string_view code);
    [[nodiscard]] wxString genre_group_label(std::string_view group_id);

    // Builds a thread-safe UTF-8 snapshot (lowercase code -> localized label) on the UI thread
    // for use by background sorting and OPDS feed generation.
    using genre_label_map = ankerl::unordered_dense::map<std::string, std::string>;
    [[nodiscard]] genre_label_map build_localized_genre_map();
}
