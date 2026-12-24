#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_export.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace litrealm::opds
{
    struct cached_book_blob
    {
        bool                   ok{};
        int                    http_status{200};
        std::string            error;
        std::vector<std::byte> bytes;
        std::string            mime;
        std::string            content_disposition;
        std::string            etag;
    };

    struct cached_cover_blob
    {
        bool                   found{};
        std::vector<std::byte> bytes;
        std::string            mime;
        std::string            etag;
    };

    struct book_cache_key
    {
        uint64_t           epoch{};
        book_item::book_id libid{};
        export_format      format{export_format::original};

        bool operator==(const book_cache_key&) const = default;
    };

    struct book_cache_key_hash
    {
        size_t operator()(const book_cache_key& k) const noexcept
        {
            size_t h = std::hash<uint64_t>{}(k.epoch);
            h ^= std::hash<uint32_t>{}(k.libid) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            h ^= std::hash<int>{}(static_cast<int>(k.format)) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            return h;
        }
    };

    struct cover_cache_key
    {
        uint64_t           epoch{};
        book_item::book_id libid{};

        bool operator==(const cover_cache_key&) const = default;
    };

    struct cover_cache_key_hash
    {
        size_t operator()(const cover_cache_key& k) const noexcept
        {
            size_t h = std::hash<uint64_t>{}(k.epoch);
            h ^= std::hash<uint32_t>{}(k.libid) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            return h;
        }
    };

    struct search_cache_key
    {
        uint64_t    epoch{};
        uint64_t    user_epoch{};
        std::string trimmed_query;

        bool operator==(const search_cache_key&) const = default;
    };

    struct search_cache_key_hash
    {
        size_t operator()(const search_cache_key& k) const noexcept
        {
            size_t h = std::hash<uint64_t>{}(k.epoch);
            h ^= std::hash<uint64_t>{}(k.user_epoch) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            h ^= std::hash<std::string>{}(k.trimmed_query) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            return h;
        }
    };

    class opds_cache
    {
    public:
        static constexpr size_t max_conversion_bytes     = 64 * 1024 * 1024;
        static constexpr size_t max_conversion_entries   = 32;
        static constexpr size_t max_single_cached_book   = 16 * 1024 * 1024;
        static constexpr size_t max_delivery_book_bytes  = 64 * 1024 * 1024;

        static constexpr size_t max_cover_bytes          = 32 * 1024 * 1024;
        static constexpr size_t max_cover_entries        = 256;

        static constexpr size_t max_search_entries       = 16;

        [[nodiscard]] std::shared_ptr<const cached_book_blob>  get_book(const book_cache_key& key);
        void                                                   put_book(const book_cache_key& key,
                                                                        std::shared_ptr<const cached_book_blob> value);

        [[nodiscard]] std::shared_ptr<const cached_cover_blob> get_cover(const cover_cache_key& key);
        void                                                   put_cover(const cover_cache_key& key,
                                                                         std::shared_ptr<const cached_cover_blob> value);

        [[nodiscard]] std::shared_ptr<const std::vector<book_item::book_id>> get_search(const search_cache_key& key);
        void                                                                 put_search(const search_cache_key& key,
                                                                                        std::shared_ptr<const std::vector<book_item::book_id>> value);

        void clear();

        [[nodiscard]] uint64_t hits() const noexcept { return m_hits.load(std::memory_order_relaxed); }
        [[nodiscard]] uint64_t misses() const noexcept { return m_misses.load(std::memory_order_relaxed); }

        [[nodiscard]] static std::string detect_image_mime(std::span<const std::byte> bytes) noexcept;
        [[nodiscard]] static std::string compute_etag(uint64_t epoch, std::string_view tag, std::span<const std::byte> bytes);

    private:
        template <typename Key, typename Val, typename Hash>
        struct byte_lru
        {
            struct node
            {
                Key                        key;
                std::shared_ptr<const Val> val;
                size_t                     bytes{};
            };

            size_t                                                      max_bytes{};
            size_t                                                      max_entries{};
            size_t                                                      cur_bytes{};
            std::list<node>                                             order;
            std::unordered_map<Key, typename std::list<node>::iterator, Hash> index;

            std::shared_ptr<const Val> get(const Key& k)
            {
                const auto it = index.find(k);
                if (it == index.end())
                {
                    return nullptr;
                }
                order.splice(order.begin(), order, it->second);
                return it->second->val;
            }

            void put(const Key& k, std::shared_ptr<const Val> v, const size_t sz)
            {
                if (const auto it = index.find(k); it != index.end())
                {
                    cur_bytes -= it->second->bytes;
                    order.erase(it->second);
                    index.erase(it);
                }

                order.push_front(node{k, std::move(v), sz});
                index.emplace(k, order.begin());
                cur_bytes += sz;

                while (order.size() > max_entries || (cur_bytes > max_bytes && order.size() > 1))
                {
                    const auto& back = order.back();
                    cur_bytes -= back.bytes;
                    index.erase(back.key);
                    order.pop_back();
                }
            }

            void clear()
            {
                order.clear();
                index.clear();
                cur_bytes = 0;
            }
        };

        std::mutex m_book_mutex;
        byte_lru<book_cache_key, cached_book_blob, book_cache_key_hash> m_books{
            .max_bytes = max_conversion_bytes, .max_entries = max_conversion_entries};

        std::mutex m_cover_mutex;
        byte_lru<cover_cache_key, cached_cover_blob, cover_cache_key_hash> m_covers{
            .max_bytes = max_cover_bytes, .max_entries = max_cover_entries};

        std::mutex m_search_mutex;
        byte_lru<search_cache_key, std::vector<book_item::book_id>, search_cache_key_hash> m_searches{
            .max_bytes = 16 * 1024 * 1024, .max_entries = max_search_entries};

        std::atomic<uint64_t> m_hits{};
        std::atomic<uint64_t> m_misses{};
    };
}
