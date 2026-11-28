#pragma once

#include "pch.hpp"

#include "books_common.hpp"

#include <condition_variable>
#include <mutex>

wxDECLARE_EVENT(EVT_COVER_READY, wxThreadEvent);

namespace ui
{
    struct cover_result
    {
        uint64_t                generation{};
        uint32_t                book_id{};
        std::vector<std::byte>  bytes;
        std::string             error;
    };

    class CoverService
    {
    public:
        explicit CoverService(wxEvtHandler* sink);
        ~CoverService();

        CoverService(const CoverService&)            = delete;
        CoverService& operator=(const CoverService&) = delete;

        void cancel();
        void request(std::shared_ptr<const litrealm::book_collection> collection, const litrealm::book_item& book);
        void stop();

    private:
        struct cover_request
        {
            std::shared_ptr<const litrealm::book_collection> collection;
            const litrealm::book_item*                       book{};
            uint64_t                                         generation{};
        };

        void run();

        wxEvtHandler*               m_sink;
        std::jthread                m_thread;
        mutable std::mutex          m_mutex;
        std::condition_variable_any m_condition;
        std::optional<cover_request>      m_pending;
        std::atomic<uint64_t>       m_generation{};
        bool                        m_stop{};
    };
}
