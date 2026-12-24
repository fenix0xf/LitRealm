#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "ui/Genres.hpp"

#include <optional>
#include <string_view>

namespace ui
{
    enum class sort_column : int
    {
        author = 0,
        title  = 1,
        series = 2,
        year   = 3,
        lang   = 4,
        size   = 5,
        rating = 6,
        format = 7,
        genre  = 8,
        date   = 9,
    };

    inline constexpr size_t sort_column_count = 10;

    [[nodiscard]] std::string_view           sort_column_key(sort_column column) noexcept;
    [[nodiscard]] std::optional<sort_column> parse_sort_column(std::string_view key) noexcept;

    struct sort_spec
    {
        sort_column column{sort_column::author};
        bool        ascending{true};

        bool operator==(const sort_spec&) const = default;
    };

    void sort_books(std::vector<const litrealm::book_item*>& books,
                    sort_spec                                spec         = {},
                    const std::atomic<bool>*                 cancel       = nullptr,
                    const genre_label_map*                   genre_labels = nullptr);
    std::vector<const litrealm::book_item*> make_sorted_catalog(const litrealm::book_collection& collection,
                                                                sort_spec                        spec         = {},
                                                                const std::atomic<bool>*         cancel       = nullptr,
                                                                const genre_label_map*           genre_labels = nullptr);
}
