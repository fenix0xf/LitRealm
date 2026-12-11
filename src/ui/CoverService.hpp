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

        // Generation of the latest request; results carry the generation they were computed for.
        [[nodiscard]] uint64_t generation() const noexcept;

    private:
        struct cover_request
        {
            std::shared_ptr<const litrealm::book_collection> collection;
            const litrealm::book_item*                       book{};
            uint64_t                                         generation{};
        };

        void run();

        wxEvtHandler*                m_sink;
        mutable std::mutex           m_mutex;
        std::condition_variable_any  m_condition;
        std::optional<cover_request> m_pending;
        std::atomic<uint64_t>        m_generation{};
        bool                         m_stop{};
        std::jthread                 m_thread;
    };
}
