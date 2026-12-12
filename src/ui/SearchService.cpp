#include "pch.hpp"

#include "ui/SearchService.hpp"

#include "ui/BookSort.hpp"

#include <chrono>

wxDEFINE_EVENT(EVT_SEARCH_RESULTS, wxThreadEvent);

namespace ui
{
    SearchService::SearchService(wxEvtHandler* sink) : m_sink{sink}
    {
        m_thread = std::jthread{[this] { run(); }};
    }

    SearchService::~SearchService()
    {
        stop();
    }

    void SearchService::cancel()
    {
        std::lock_guard lock{m_mutex};
        m_generation.fetch_add(1);
        m_cancel.store(true);
        m_pending.reset();
        m_condition.notify_all();
    }

    void SearchService::search(std::shared_ptr<const litrealm::book_collection> collection,
                               std::string                                      query,
                               litrealm::search_options                         options,
                               const sort_spec                                  sort)
    {
        if (!collection)
        {
            return;
        }

        std::lock_guard lock{m_mutex};
        const auto      generation = m_generation.fetch_add(1) + 1;

        m_cancel.store(true);
        m_pending = request{
            .collection   = std::move(collection),
            .query        = std::move(query),
            .options      = options,
            .sort         = sort,
            .generation   = generation,
            .catalog_sort = false,
        };

        m_condition.notify_one();
    }

    void SearchService::sort_catalog(std::shared_ptr<const litrealm::book_collection> collection, const sort_spec sort)
    {
        if (!collection)
        {
            return;
        }

        std::lock_guard lock{m_mutex};
        const auto      generation = m_generation.fetch_add(1) + 1;

        m_cancel.store(true);
        m_pending = request{
            .collection   = std::move(collection),
            .query        = {},
            .options      = {},
            .sort         = sort,
            .generation   = generation,
            .catalog_sort = true,
        };

        m_condition.notify_one();
    }

    void SearchService::stop()
    {
        {
            std::lock_guard lock{m_mutex};
            m_stop = true;
            m_generation.fetch_add(1);
            m_cancel.store(true);
            m_pending.reset();
            m_condition.notify_all();
        }

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    uint64_t SearchService::generation() const noexcept
    {
        return m_generation.load();
    }

    void SearchService::run()
    {
        for (;;)
        {
            request current;

            {
                std::unique_lock lock{m_mutex};
                m_condition.wait(lock, [this] { return m_stop || m_pending.has_value(); });

                if (m_stop)
                {
                    return;
                }

                current = std::move(*m_pending);
                m_pending.reset();

                // Cleared under the lock so that a concurrent stop() can not slip in between
                // the m_stop check above and this line and be forgotten.
                m_cancel.store(false);
            }

            try
            {
                const auto started = std::chrono::steady_clock::now();
                std::vector<const litrealm::book_item*> books;

                if (current.catalog_sort)
                {
                    books = make_sorted_catalog(*current.collection, current.sort, &m_cancel);
                }
                else
                {
                    auto options   = current.options;
                    options.cancel = &m_cancel;

                    const auto found = current.collection->search(current.query, options);

                    if (m_cancel.load() || current.generation != m_generation.load())
                    {
                        continue;
                    }

                    books.reserve(found.size());

                    for (const auto& book : found)
                    {
                        books.push_back(&book.get());
                    }

                    sort_books(books, current.sort, &m_cancel);
                }

                if (m_cancel.load() || current.generation != m_generation.load())
                {
                    continue;
                }

                auto result          = std::make_shared<search_result>();
                result->generation   = current.generation;
                result->query        = current.query;
                result->books        = std::move(books);
                result->elapsed_ms   =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
                result->catalog_sort = current.catalog_sort;
                result->sort         = current.sort;

                if (m_sink)
                {
                    auto* event = new wxThreadEvent{EVT_SEARCH_RESULTS};
                    event->SetPayload(result);
                    wxQueueEvent(m_sink, event);
                }
            }
            catch (const std::exception& e)
            {
                // Report the failure to the caller; otherwise the window stays on "Searching...".
                auto result        = std::make_shared<search_result>();
                result->generation = current.generation;
                result->query      = current.query;
                result->error      = e.what();

                if (m_sink)
                {
                    auto* event = new wxThreadEvent{EVT_SEARCH_RESULTS};
                    event->SetPayload(result);
                    wxQueueEvent(m_sink, event);
                }
            }
            catch (...)
            {
                auto result        = std::make_shared<search_result>();
                result->generation = current.generation;
                result->query      = current.query;
                result->error      = "unknown search error";

                if (m_sink)
                {
                    auto* event = new wxThreadEvent{EVT_SEARCH_RESULTS};
                    event->SetPayload(result);
                    wxQueueEvent(m_sink, event);
                }
            }
        }
    }
}
