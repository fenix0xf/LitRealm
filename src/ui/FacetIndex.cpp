#include "pch.hpp"

#include "ui/FacetIndex.hpp"

#include <algorithm>

wxDEFINE_EVENT(EVT_FACETS_READY, wxThreadEvent);

namespace ui
{
    FacetIndex::FacetIndex(wxEvtHandler* sink) : m_sink{sink}
    {
        m_thread = std::jthread{[this] { run(); }};
    }

    FacetIndex::~FacetIndex()
    {
        stop();
    }

    void FacetIndex::cancel()
    {
        std::lock_guard lock{m_mutex};
        if (m_active && m_active->cancel_token)
        {
            m_active->cancel_token->store(true, std::memory_order_relaxed);
        }
        m_queue.clear();
        m_cv.notify_all();
    }

    void FacetIndex::stop()
    {
        {
            std::lock_guard lock{m_mutex};
            m_stop = true;
            if (m_active && m_active->cancel_token)
            {
                m_active->cancel_token->store(true, std::memory_order_relaxed);
            }
            m_queue.clear();
            m_cv.notify_all();
        }
        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    void FacetIndex::enqueue(job j)
    {
        if (!j.collection)
        {
            return;
        }
        j.cancel_token = std::make_shared<std::atomic<bool>>(false);

        std::lock_guard lock{m_mutex};
        // Cancel an in-flight job ONLY if it is of the same kind or belongs to a superseded (epoch, filter).
        // This guarantees request_low_cardinality and request_authors/series for the same generation never cancel each other.
        if (m_active && m_active->cancel_token)
        {
            const bool same_kind  = (m_active->kind == j.kind);
            const bool stale_gen  = (m_active->library_epoch != j.library_epoch || m_active->filter != j.filter);
            if (same_kind || stale_gen)
            {
                m_active->cancel_token->store(true, std::memory_order_relaxed);
            }
        }
        std::erase_if(m_queue, [&](const job& existing)
        {
            return existing.kind == j.kind
                || existing.library_epoch != j.library_epoch
                || existing.filter != j.filter;
        });
        m_queue.push_back(std::move(j));
        m_cv.notify_one();
    }

    void FacetIndex::request_low_cardinality(std::shared_ptr<const litrealm::book_collection> collection,
                                             const uint64_t                                   library_epoch,
                                             const litrealm::books_filter                     filter)
    {
        enqueue(job{
            .collection    = std::move(collection),
            .library_epoch = library_epoch,
            .filter        = filter,
            .kind          = facet_kind::low_cardinality,
        });
    }

    void FacetIndex::request_authors(std::shared_ptr<const litrealm::book_collection> collection,
                                     const uint64_t                                   library_epoch,
                                     const litrealm::books_filter                     filter)
    {
        enqueue(job{
            .collection    = std::move(collection),
            .library_epoch = library_epoch,
            .filter        = filter,
            .kind          = facet_kind::authors,
        });
    }

    void FacetIndex::request_series(std::shared_ptr<const litrealm::book_collection> collection,
                                    const uint64_t                                   library_epoch,
                                    const litrealm::books_filter                     filter)
    {
        enqueue(job{
            .collection    = std::move(collection),
            .library_epoch = library_epoch,
            .filter        = filter,
            .kind          = facet_kind::series,
        });
    }

    void FacetIndex::run()
    {
        for (;;)
        {
            job current;
            {
                std::unique_lock lock{m_mutex};
                m_active.reset();
                m_cv.wait(lock, [this] { return m_stop || !m_queue.empty(); });
                if (m_stop)
                {
                    return;
                }
                current = std::move(m_queue.front());
                m_queue.pop_front();
                m_active = active_job_info{
                    .library_epoch = current.library_epoch,
                    .filter        = current.filter,
                    .kind          = current.kind,
                    .cancel_token  = current.cancel_token,
                };
            }

            try
            {
                auto payload           = std::make_shared<facet_ready_payload>();
                payload->library_epoch = current.library_epoch;
                payload->filter        = current.filter;
                payload->kind          = current.kind;

                if (current.kind == facet_kind::low_cardinality)
                {
                    payload->low = std::make_shared<litrealm::low_cardinality_facets>(
                        litrealm::build_low_cardinality_facets(*current.collection, current.filter, current.cancel_token.get()));
                }
                else if (current.kind == facet_kind::authors)
                {
                    payload->list = std::make_shared<std::vector<litrealm::facet_count_entry>>(
                        litrealm::build_author_facets(*current.collection, current.filter, current.cancel_token.get()));
                }
                else
                {
                    payload->list = std::make_shared<std::vector<litrealm::facet_count_entry>>(
                        litrealm::build_series_facets(*current.collection, current.filter, current.cancel_token.get()));
                }

                if (current.cancel_token->load(std::memory_order_relaxed))
                {
                    continue;
                }

                if (m_sink)
                {
                    auto* ev = new wxThreadEvent{EVT_FACETS_READY};
                    ev->SetPayload(payload);
                    wxQueueEvent(m_sink, ev);
                }
            }
            catch (...)
            {
            }
        }
    }
}
