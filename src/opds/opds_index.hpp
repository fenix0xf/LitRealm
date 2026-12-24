#pragma once

#include "pch.hpp"

#include "books_common.hpp"

#include <atomic>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace litrealm::opds
{
    struct csr_bucket
    {
        std::string key;
        std::string display;
        uint32_t    offset{};
        uint32_t    count{};
    };

    struct prefix_bucket
    {
        std::string prefix;       // 1-codepoint or 2-codepoint uppercase/normalized prefix
        uint32_t    bucket_begin{}; // slice into sorted author_buckets / series_buckets
        uint32_t    bucket_count{};
        bool        has_subprefixes{};
    };

    struct opds_genre_group
    {
        std::string         group_id;
        uint32_t            total_books{};
        std::vector<size_t> subgenre_indices; // indices into opds_index::genre_buckets
    };

    // Compact read-only catalog navigation index using flat CSR arrays (zero 150k heap vectors).
    struct opds_index
    {
        static constexpr size_t drilldown_threshold = 50;

        size_t                             active_book_count{};
        std::vector<book_item::book_id>    recent_books;

        // Genres (flat CSR)
        std::vector<opds_genre_group>      genre_groups;
        std::vector<csr_bucket>            genre_buckets;
        std::vector<book_item::book_id>    genre_items;
        ankerl::unordered_dense::map<std::string, size_t> genre_lookup;

        // Authors (flat CSR, sorted by normalized key)
        std::vector<csr_bucket>            author_buckets;
        std::vector<book_item::book_id>    author_items;
        std::vector<prefix_bucket>         author_prefixes_1;
        ankerl::unordered_dense::map<std::string, std::vector<prefix_bucket>> author_prefixes_2;

        // Series (flat CSR, sorted by normalized key)
        std::vector<csr_bucket>            series_buckets;
        std::vector<book_item::book_id>    series_items;
        std::vector<prefix_bucket>         series_prefixes_1;
        ankerl::unordered_dense::map<std::string, std::vector<prefix_bucket>> series_prefixes_2;

        [[nodiscard]] std::span<const book_item::book_id> slice_genre(const size_t idx) const noexcept
        {
            if (idx >= genre_buckets.size()) return {};
            const auto& b = genre_buckets[idx];
            return std::span<const book_item::book_id>{genre_items}.subspan(b.offset, b.count);
        }

        [[nodiscard]] std::span<const book_item::book_id> slice_author(const size_t idx) const noexcept
        {
            if (idx >= author_buckets.size()) return {};
            const auto& b = author_buckets[idx];
            return std::span<const book_item::book_id>{author_items}.subspan(b.offset, b.count);
        }

        [[nodiscard]] std::span<const book_item::book_id> slice_series(const size_t idx) const noexcept
        {
            if (idx >= series_buckets.size()) return {};
            const auto& b = series_buckets[idx];
            return std::span<const book_item::book_id>{series_items}.subspan(b.offset, b.count);
        }
    };

    [[nodiscard]] opds_index build_opds_index(const book_collection&   collection,
                                              const std::atomic<bool>* cancel = nullptr);
}
