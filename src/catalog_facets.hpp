#pragma once

#include "pch.hpp"

#include "books_common.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace litrealm
{
    struct facet_count_entry
    {
        std::string key;     // canonical normalized/code key used in search operators
        std::string display; // raw display text (author/series name or code)
        uint32_t    count{};
    };

    struct genre_facet_group
    {
        std::string                    group_id;
        uint32_t                       total_count{}; // distinct books matching at least one genre in this group
        std::vector<facet_count_entry> subgenres;
    };

    struct low_cardinality_facets
    {
        std::vector<genre_facet_group> genre_groups;
        std::vector<facet_count_entry> languages;
        std::vector<facet_count_entry> formats;
    };

    struct user_library_facets
    {
        uint32_t                       favorites{};
        uint32_t                       want{};
        uint32_t                       reading{};
        uint32_t                       read{};
        uint32_t                       with_notes{};
        std::vector<facet_count_entry> shelves;
    };

    enum class facet_click_mode
    {
        replace,
        append_and,
        append_negate,
    };

    [[nodiscard]] low_cardinality_facets         build_low_cardinality_facets(const book_collection&   collection,
                                                                              books_filter             filter,
                                                                              const std::atomic<bool>* cancel = nullptr);
    [[nodiscard]] user_library_facets            build_user_library_facets(const book_collection&   collection,
                                                                           const user_library_view* user_view,
                                                                           books_filter             filter);
    [[nodiscard]] std::vector<facet_count_entry> build_author_facets(const book_collection&   collection,
                                                                     books_filter             filter,
                                                                     const std::atomic<bool>* cancel = nullptr);
    [[nodiscard]] std::vector<facet_count_entry> build_series_facets(const book_collection&   collection,
                                                                     books_filter             filter,
                                                                     const std::atomic<bool>* cancel = nullptr);

    // Combines a clicked facet clause (e.g. `genre:sf_fantasy`) with the current search query.
    // Respects top-level unquoted uppercase OR branches by distributing appended clauses across branches.
    [[nodiscard]] std::string apply_facet_clause(std::string_view current_query,
                                                 std::string_view clause,
                                                 facet_click_mode mode);
}
