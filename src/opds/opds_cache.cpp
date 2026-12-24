#include "pch.hpp"

#include "opds/opds_cache.hpp"

#include <format>

namespace litrealm::opds
{
    std::shared_ptr<const cached_book_blob> opds_cache::get_book(const book_cache_key& key)
    {
        std::lock_guard lock{m_book_mutex};
        auto            res = m_books.get(key);
        if (res) m_hits.fetch_add(1, std::memory_order_relaxed);
        else m_misses.fetch_add(1, std::memory_order_relaxed);
        return res;
    }

    void opds_cache::put_book(const book_cache_key& key, std::shared_ptr<const cached_book_blob> value)
    {
        if (!value || !value->ok || value->bytes.size() > max_single_cached_book)
        {
            return;
        }
        std::lock_guard lock{m_book_mutex};
        const size_t    sz = value->bytes.size() + 128;
        m_books.put(key, std::move(value), sz);
    }

    std::shared_ptr<const cached_cover_blob> opds_cache::get_cover(const cover_cache_key& key)
    {
        std::lock_guard lock{m_cover_mutex};
        auto            res = m_covers.get(key);
        if (res) m_hits.fetch_add(1, std::memory_order_relaxed);
        else m_misses.fetch_add(1, std::memory_order_relaxed);
        return res;
    }

    void opds_cache::put_cover(const cover_cache_key& key, std::shared_ptr<const cached_cover_blob> value)
    {
        if (!value || value->bytes.size() > max_cover_bytes / 2)
        {
            return;
        }
        std::lock_guard lock{m_cover_mutex};
        // Cache both positive images and negative 404 misses (tiny 64B footprint).
        const size_t sz = value->found ? (value->bytes.size() + 64) : 64;
        m_covers.put(key, std::move(value), sz);
    }

    std::shared_ptr<const std::vector<book_item::book_id>> opds_cache::get_search(const search_cache_key& key)
    {
        std::lock_guard lock{m_search_mutex};
        auto            res = m_searches.get(key);
        if (res) m_hits.fetch_add(1, std::memory_order_relaxed);
        else m_misses.fetch_add(1, std::memory_order_relaxed);
        return res;
    }

    void opds_cache::put_search(const search_cache_key&                                key,
                                std::shared_ptr<const std::vector<book_item::book_id>> value)
    {
        if (!value)
        {
            return;
        }
        std::lock_guard lock{m_search_mutex};
        const size_t    sz = value->size() * sizeof(book_item::book_id) + 64;
        m_searches.put(key, std::move(value), sz);
    }

    void opds_cache::clear()
    {
        {
            std::lock_guard lock{m_book_mutex};
            m_books.clear();
        }
        {
            std::lock_guard lock{m_cover_mutex};
            m_covers.clear();
        }
        {
            std::lock_guard lock{m_search_mutex};
            m_searches.clear();
        }
    }

    std::string opds_cache::detect_image_mime(const std::span<const std::byte> bytes) noexcept
    {
        if (bytes.size() >= 3 && bytes[0] == std::byte{0xFF} && bytes[1] == std::byte{0xD8} && bytes[2] == std::byte{0xFF})
        {
            return "image/jpeg";
        }
        if (bytes.size() >= 8 && bytes[0] == std::byte{0x89} && bytes[1] == std::byte{'P'}
            && bytes[2] == std::byte{'N'} && bytes[3] == std::byte{'G'})
        {
            return "image/png";
        }
        if (bytes.size() >= 6 && bytes[0] == std::byte{'G'} && bytes[1] == std::byte{'I'} && bytes[2] == std::byte{'F'})
        {
            return "image/gif";
        }
        if (bytes.size() >= 12 && bytes[0] == std::byte{'R'} && bytes[1] == std::byte{'I'}
            && bytes[2] == std::byte{'F'} && bytes[3] == std::byte{'F'}
            && bytes[8] == std::byte{'W'} && bytes[9] == std::byte{'E'}
            && bytes[10] == std::byte{'B'} && bytes[11] == std::byte{'P'})
        {
            return "image/webp";
        }
        return "image/jpeg";
    }

    std::string opds_cache::compute_etag(const uint64_t                   epoch,
                                         const std::string_view           tag,
                                         const std::span<const std::byte> bytes)
    {
        // Fast FNV-1a 64-bit over epoch + tag + bytes.
        uint64_t h = 14695981039346656037ULL ^ epoch;
        for (const unsigned char c : tag)
        {
            h ^= c;
            h *= 1099511628211ULL;
        }
        for (const std::byte b : bytes)
        {
            h ^= static_cast<unsigned char>(b);
            h *= 1099511628211ULL;
        }
        return std::format("\"{:x}-{:x}-{:x}\"", epoch, bytes.size(), h);
    }
}
