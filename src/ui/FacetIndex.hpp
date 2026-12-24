#pragma once

#include "pch.hpp"

#include "catalog_facets.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

wxDECLARE_EVENT(EVT_FACETS_READY, wxThreadEvent);

namespace ui
{
    enum class facet_kind
    {
        low_cardinality,
        authors,
        series,
    };

    struct facet_ready_payload
    {
        uint64_t                                                      library_epoch{};
        litrealm::books_filter                                        filter{litrealm::books_filter::active};
        facet_kind                                                    kind{facet_kind::low_cardinality};
        std::shared_ptr<const litrealm::low_cardinality_facets>       low;
        std::shared_ptr<const std::vector<litrealm::facet_count_entry>> list;
    };

    class FacetIndex
    {
    public:
        explicit FacetIndex(wxEvtHandler* sink);
        ~FacetIndex();

        FacetIndex(const FacetIndex&)            = delete;
        FacetIndex& operator=(const FacetIndex&) = delete;

        void cancel();
        void stop();

        void request_low_cardinality(std::shared_ptr<const litrealm::book_collection> collection,
                                     uint64_t                                         library_epoch,
                                     litrealm::books_filter                           filter);
        void request_authors(std::shared_ptr<const litrealm::book_collection> collection,
                             uint64_t                                         library_epoch,
                             litrealm::books_filter                           filter);
        void request_series(std::shared_ptr<const litrealm::book_collection> collection,
                            uint64_t                                         library_epoch,
                            litrealm::books_filter                           filter);

    private:
        struct job
        {
            std::shared_ptr<const litrealm::book_collection> collection;
            uint64_t                                         library_epoch{};
            litrealm::books_filter                           filter{litrealm::books_filter::active};
            facet_kind                                       kind{facet_kind::low_cardinality};
            std::shared_ptr<std::atomic<bool>>               cancel_token;
        };

        struct active_job_info
        {
            uint64_t                           library_epoch{};
            litrealm::books_filter             filter{litrealm::books_filter::active};
            facet_kind                         kind{facet_kind::low_cardinality};
            std::shared_ptr<std::atomic<bool>> cancel_token;
        };

        void enqueue(job j);
        void run();

        wxEvtHandler*                  m_sink{};
        mutable std::mutex             m_mutex;
        std::condition_variable_any    m_cv;
        std::deque<job>                m_queue;
        std::optional<active_job_info> m_active;
        bool                           m_stop{};
        std::jthread                   m_thread;
    };
}
