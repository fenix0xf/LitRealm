#pragma once

#include "pch.hpp"

#include "books_common.hpp"

#include <condition_variable>
#include <list>
#include <mutex>

wxDECLARE_EVENT(EVT_COVER_READY, wxThreadEvent);

namespace ui
{
    struct cover_result
    {
        uint64_t               generation{};
        std::vector<std::byte> bytes;
        std::string            annotation_html;
        std::string            error;
    };

    class CoverService
    {
    public:
        explicit CoverService(wxEvtHandler* sink);
        ~CoverService();

        CoverService(const CoverService&)            = delete;
        CoverService& operator=(const CoverService&) = delete;

        void cancel();
        void clear_cache();
        [[nodiscard]] std::optional<cover_result> try_get_cached(litrealm::book_item::book_id id);
        void request(std::shared_ptr<const litrealm::book_collection> collection, const litrealm::book_item& book);
        void stop();

        // Generation of the latest request; results carry the generation they were computed for.
        [[nodiscard]] uint64_t generation() const noexcept;

    private:
        struct cover_request
        {
            std::shared_ptr<const litrealm::book_collection> collection;
            const litrealm::book_item*                       book{};
            uint64_t                                         generation{};
        };

        struct cache_entry
        {
            litrealm::book_item::book_id id{};
            std::vector<std::byte>       bytes;
            std::string                  annotation_html;
            std::string                  cover_error;
        };

        static constexpr size_t max_cache_entries = 64;
        static constexpr size_t max_cache_bytes   = 32 * 1024 * 1024;

        void run();

        wxEvtHandler*                m_sink;
        mutable std::mutex           m_mutex;
        std::condition_variable_any  m_condition;
        std::optional<cover_request> m_pending;
        std::atomic<uint64_t>        m_generation{};
        bool                         m_stop{};

        std::list<cache_entry>                                                          m_lru;
        ankerl::unordered_dense::map<litrealm::book_item::book_id, std::list<cache_entry>::iterator> m_lru_map;
        size_t                                                                          m_cache_bytes{};
        uint64_t                                                                        m_cache_epoch{};

        std::jthread m_thread;
    };
}
