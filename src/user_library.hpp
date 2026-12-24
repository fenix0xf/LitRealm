#pragma once

#include "pch.hpp"

#include "books_common.hpp"

#include <atomic>
#include <expected>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace litrealm
{
    struct user_collection_data
    {
        std::vector<user_book_entry> entries;
    };

    class user_library_store
    {
    public:
        static constexpr int current_schema_version = 1;

        int                                     schema_version{current_schema_version};
        std::map<std::string, user_collection_data> collections;

        // Derives a stable namespace key from collection_name (stripping trailing date stamps)
        // with fallback to the normalized .inpx filename stem.
        [[nodiscard]] static std::string make_collection_key(std::string_view             collection_name,
                                                             const std::filesystem::path& inpx_path);

        // Builds a matching fingerprint: normalized_first_author + "\t" + normalized_title.
        [[nodiscard]] static std::string make_book_fingerprint(const book_item& book);

        [[nodiscard]] static std::expected<user_library_store, std::string> load(const std::filesystem::path& file_path);
        [[nodiscard]] std::expected<void, std::string>                      save(const std::filesystem::path& file_path) const;

        // Builds a thread-safe, by-value immutable view for `collection`.
        // Matches exact libid first; runs at most a single pass over `collection.data` ONLY if any entries
        // remained unmatched by libid and carry a non-empty fingerprint.
        [[nodiscard]] std::shared_ptr<const user_library_view> build_view(
            std::string_view         collection_key,
            const book_collection&   collection,
            uint64_t                 epoch            = 1,
            const std::atomic<bool>* cancel           = nullptr,
            std::vector<std::pair<book_item::book_id, book_item::book_id>>* remapped_libids = nullptr) const;

        // Fast O(user_entries) view rebuild for live UI edits where resolved libids are already known.
        [[nodiscard]] std::shared_ptr<const user_library_view> build_view_fast(
            std::string_view       collection_key,
            const book_collection& collection,
            uint64_t               epoch) const;

        [[nodiscard]] user_book_entry          get_entry(std::string_view collection_key, const book_item& book) const;
        void                                   set_entry(std::string_view collection_key, user_book_entry entry);
        void                                   remap_entry_libids(std::string_view collection_key,
                                                                  std::span<const std::pair<book_item::book_id, book_item::book_id>> remaps);
        [[nodiscard]] std::vector<std::string> known_shelves(std::string_view collection_key) const;
    };
}
