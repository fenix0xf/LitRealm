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

    void CoverService::clear_cache()
    {
        std::lock_guard lock{m_mutex};
        ++m_cache_epoch;
        m_lru.clear();
        m_lru_map.clear();
        m_cache_bytes = 0;
    }

    std::optional<cover_result> CoverService::try_get_cached(const litrealm::book_item::book_id id)
    {
        std::lock_guard lock{m_mutex};
        const auto      it = m_lru_map.find(id);
        if (it == m_lru_map.end())
        {
            return std::nullopt;
        }

        m_lru.splice(m_lru.begin(), m_lru, it->second);
        cover_result out;
        out.generation      = m_generation.load();
        out.bytes           = it->second->bytes;
        out.annotation_html = it->second->annotation_html;
        out.error           = it->second->cover_error;
        return out;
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

            const auto book_id     = current.book->unique_id;
            uint64_t   cache_epoch = 0;
            bool       cached      = false;

            {
                std::lock_guard lock{m_mutex};
                cache_epoch = m_cache_epoch;

                if (const auto it = m_lru_map.find(book_id); it != m_lru_map.end())
                {
                    m_lru.splice(m_lru.begin(), m_lru, it->second);
                    result->bytes           = it->second->bytes;
                    result->annotation_html = it->second->annotation_html;
                    result->error           = it->second->cover_error;
                    cached                  = true;
                }
            }

            if (!cached)
            {
                bool cacheable = false;

                try
                {
                    auto preview = litrealm::extract_preview(*current.collection, *current.book);

                    if (!preview)
                    {
                        result->error = preview.error();
                    }
                    else
                    {
                        result->bytes           = std::move(preview->cover_bytes);
                        result->annotation_html = std::move(preview->annotation_html);
                        result->error           = std::move(preview->cover_error);
                        cacheable               = true;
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

                if (cacheable)
                {
                    const size_t entry_bytes = result->bytes.size() + result->annotation_html.size();

                    if (entry_bytes <= max_cache_bytes)
                    {
                        std::lock_guard lock{m_mutex};

                        // Do not poison the new library's cache if clear_cache() ran during extraction.
                        if (cache_epoch == m_cache_epoch)
                        {
                            if (const auto existing = m_lru_map.find(book_id); existing != m_lru_map.end())
                            {
                                m_cache_bytes -= existing->second->bytes.size() + existing->second->annotation_html.size();
                                m_lru.erase(existing->second);
                                m_lru_map.erase(existing);
                            }

                            while (!m_lru.empty()
                                   && (m_lru.size() >= max_cache_entries || m_cache_bytes + entry_bytes > max_cache_bytes))
                            {
                                const auto& back = m_lru.back();
                                m_cache_bytes -= back.bytes.size() + back.annotation_html.size();
                                m_lru_map.erase(back.id);
                                m_lru.pop_back();
                            }

                            m_lru.push_front(cache_entry{
                                .id              = book_id,
                                .bytes           = result->bytes,
                                .annotation_html = result->annotation_html,
                                .cover_error     = result->error,
                            });
                            m_lru_map.emplace(book_id, m_lru.begin());
                            m_cache_bytes += entry_bytes;
                        }
                    }
                }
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
