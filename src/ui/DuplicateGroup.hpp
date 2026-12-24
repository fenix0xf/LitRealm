#pragma once

#include "pch.hpp"

#include "books_common.hpp"

#include <atomic>
#include <span>
#include <vector>

namespace ui
{
    using edition_group_map =
        ankerl::unordered_dense::map<litrealm::book_item::book_id, std::vector<const litrealm::book_item*>>;

    struct duplicate_group_result
    {
        std::vector<const litrealm::book_item*> canonical_books;
        edition_group_map                       edition_groups; // only populated for groups with size > 1
        size_t                                  hidden_count{};
    };

    // Deterministic strict weak ordering: returns true if `lhs` is strictly preferred over `rhs`
    // as the canonical edition (!deleted > rate > date > format > size > unique_id).
    [[nodiscard]] bool is_better_canonical_edition(const litrealm::book_item& lhs,
                                                   const litrealm::book_item& rhs) noexcept;

    // Non-destructively groups editions sharing (normalized last name, first initial, normalized title, lang).
    // Books with missing author or missing title are never merged.
    [[nodiscard]] duplicate_group_result group_duplicates(std::span<const litrealm::book_item* const> books,
                                                          const std::atomic<bool>*                    cancel = nullptr);
}
