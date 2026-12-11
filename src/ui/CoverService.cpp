#include "pch.hpp"

#include "ui/CoverService.hpp"

#include "books_cover.hpp"

wxDEFINE_EVENT(EVT_COVER_READY, wxThreadEvent);

namespace ui
{
    CoverService::CoverService(wxEvtHandler* sink) : m_sink{sink}
    {
        m_thread = std::jthread{[this] { run(); }};
    }

    CoverService::~CoverService()
    {
        stop();
    }

    void CoverService::cancel()
    {
        std::lock_guard lock{m_mutex};
        m_generation.fetch_add(1);
        m_pending.reset();
        m_condition.notify_all();
    }

    void CoverService::request(std::shared_ptr<const litrealm::book_collection> collection, const litrealm::book_item& book)
    {
        if (!collection)
        {
            return;
        }

        std::lock_guard lock{m_mutex};
        m_pending = cover_request{
            .collection = std::move(collection),
            .book       = &book,
            .generation = m_generation.fetch_add(1) + 1,
        };

        m_condition.notify_one();
    }

    void CoverService::stop()
    {
        {
            std::lock_guard lock{m_mutex};
            m_stop = true;
            m_generation.fetch_add(1);
            m_pending.reset();
            m_condition.notify_all();
        }

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    uint64_t CoverService::generation() const noexcept
    {
        return m_generation.load();
    }

    void CoverService::run()
    {
        for (;;)
        {
            cover_request current;

            {
                std::unique_lock lock{m_mutex};
                m_condition.wait(lock, [this] { return m_stop || m_pending.has_value(); });

                if (m_stop)
                {
                    return;
                }

                current = std::move(*m_pending);
                m_pending.reset();
            }

            auto result        = std::make_shared<cover_result>();
            result->generation = current.generation;

            try
            {
                auto bytes = litrealm::extract_cover(*current.collection, *current.book);

                if (!bytes)
                {
                    result->error = bytes.error();
                }
                else
                {
                    result->bytes = std::move(*bytes);
                }
            }
            catch (const std::exception& e)
            {
                result->error = e.what();
            }
            catch (...)
            {
                result->error = "unknown cover error";
            }

            if (current.generation != m_generation.load())
            {
                continue;
            }

            if (m_sink)
            {
                auto* event = new wxThreadEvent{EVT_COVER_READY};
                event->SetPayload(result);
                wxQueueEvent(m_sink, event);
            }
        }
    }
}
