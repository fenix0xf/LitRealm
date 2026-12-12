#include "pch.hpp"

#include "ui/ExportService.hpp"

#include "books_export.hpp"

wxDEFINE_EVENT(EVT_EXPORT_PROGRESS, wxThreadEvent);
wxDEFINE_EVENT(EVT_EXPORT_DONE, wxThreadEvent);

namespace ui
{
    ExportService::ExportService(wxEvtHandler* sink) : m_sink{sink}
    {
        m_thread = std::jthread{[this] { run(); }};
    }

    ExportService::~ExportService()
    {
        stop();
    }

    void ExportService::export_books(std::shared_ptr<const litrealm::book_collection> collection,
                                     std::vector<const litrealm::book_item*>          books,
                                     std::filesystem::path                            output_dir,
                                     std::string                                      filename_template)
    {
        if (!collection || books.empty())
        {
            return;
        }

        std::lock_guard lock{m_mutex};
        m_queue.push_back(export_job{
            .collection        = std::move(collection),
            .books             = std::move(books),
            .output_dir        = std::move(output_dir),
            .filename_template = std::move(filename_template),
            .open_in_reader    = false,
        });
        m_condition.notify_one();
    }

    void ExportService::open_book(std::shared_ptr<const litrealm::book_collection> collection,
                                  const litrealm::book_item&                       book,
                                  std::filesystem::path                            open_dir)
    {
        if (!collection)
        {
            return;
        }

        std::lock_guard lock{m_mutex};
        m_queue.push_back(export_job{
            .collection        = std::move(collection),
            .books             = {&book},
            .output_dir        = std::move(open_dir),
            .filename_template = std::string{litrealm::default_filename_template},
            .open_in_reader    = true,
        });
        m_condition.notify_one();
    }

    void ExportService::stop()
    {
        {
            std::lock_guard lock{m_mutex};
            m_stop.store(true);
            m_queue.clear();
            m_condition.notify_all();
        }

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    void ExportService::prune_open_dir(const std::filesystem::path& dir, const size_t max_files, const uint64_t max_bytes)
    {
        struct entry_info
        {
            std::filesystem::path           path;
            uint64_t                        size{};
            std::filesystem::file_time_type mtime;
        };

        std::error_code         ec;
        std::vector<entry_info> files;
        uint64_t                total_bytes{};

        std::filesystem::directory_iterator it{dir, ec};
        if (ec)
        {
            return;
        }

        const std::filesystem::directory_iterator end;
        while (it != end)
        {
            std::error_code entry_ec;
            if (it->is_regular_file(entry_ec) && !entry_ec)
            {
                const auto size = it->file_size(entry_ec);

                if (!entry_ec)
                {
                    const auto mtime = it->last_write_time(entry_ec);

                    if (!entry_ec)
                    {
                        files.push_back(entry_info{it->path(), size, mtime});
                        total_bytes += size;
                    }
                }
            }

            it.increment(ec);
            if (ec)
            {
                break;
            }
        }

        if (files.size() <= max_files && total_bytes <= max_bytes)
        {
            return;
        }

        // Oldest first.
        std::ranges::sort(files, [](const entry_info& lhs, const entry_info& rhs)
        {
            return lhs.mtime < rhs.mtime;
        });

        size_t remaining = files.size();

        for (const auto& file : files)
        {
            if (remaining <= max_files && total_bytes <= max_bytes)
            {
                break;
            }

            std::error_code rm_ec;
            std::filesystem::remove(file.path, rm_ec);

            if (!rm_ec)
            {
                --remaining;
                total_bytes = total_bytes >= file.size ? total_bytes - file.size : 0;
            }
        }
    }

    void ExportService::run()
    {
        for (;;)
        {
            export_job current;

            {
                std::unique_lock lock{m_mutex};
                m_condition.wait(lock, [this] { return m_stop.load() || !m_queue.empty(); });

                if (m_stop.load())
                {
                    return;
                }

                current = std::move(m_queue.front());
                m_queue.pop_front();
            }

            auto result            = std::make_shared<export_result>();
            result->open_in_reader = current.open_in_reader;
            result->output_dir     = current.output_dir;

            try
            {
                if (current.open_in_reader && !current.books.empty())
                {
                    std::error_code ec;
                    std::filesystem::create_directories(current.output_dir, ec);

                    if (ec)
                    {
                        result->failed      = 1;
                        result->first_error = ec.message();
                    }
                    else
                    {
                        const auto& book = *current.books.front();
                        const auto  name = litrealm::make_export_filename(book, current.filename_template);

                        if (!name)
                        {
                            result->failed      = 1;
                            result->first_error = name.error();
                        }
                        else
                        {
                            const auto target = current.output_dir / litrealm::path_from_utf8(*name);

                            // Reuse an existing non-empty file in open/ to avoid Windows sharing-violation
                            // errors when re-opening a book currently held open by a reader.
                            std::error_code stat_ec;
                            const bool      reuse = std::filesystem::is_regular_file(target, stat_ec) && !stat_ec
                                                    && std::filesystem::file_size(target, stat_ec) > 0 && !stat_ec;

                            if (reuse)
                            {
                                result->succeeded = 1;
                                result->last_path = target;
                            }
                            else
                            {
                                const auto exported =
                                    litrealm::export_book(*current.collection, book, current.output_dir, current.filename_template);

                                if (exported)
                                {
                                    result->succeeded = 1;
                                    result->last_path = *exported;
                                    prune_open_dir(current.output_dir);
                                }
                                else
                                {
                                    result->failed      = 1;
                                    result->first_error = exported.error();
                                }
                            }
                        }
                    }
                }
                else
                {
                    const size_t total = current.books.size();

                    for (size_t i = 0; i < total; ++i)
                    {
                        if (m_stop.load())
                        {
                            break;
                        }

                        bool skipped = false;

                        if (const auto name = litrealm::make_export_filename(*current.books[i], current.filename_template))
                        {
                            const auto      target = current.output_dir / litrealm::path_from_utf8(*name);
                            std::error_code status_ec;
                            const auto      type = std::filesystem::symlink_status(target, status_ec).type();

                            // Skip existing regular files and symlinks (including dangling symlinks);
                            // directories fall through to export_book() so they are reported as errors.
                            if (!status_ec
                                && (type == std::filesystem::file_type::regular || type == std::filesystem::file_type::symlink))
                            {
                                ++result->skipped;
                                result->skipped_files.push_back(target);
                                skipped = true;
                            }
                        }

                        if (!skipped)
                        {
                            const auto exported = litrealm::export_book(*current.collection,
                                                                        *current.books[i],
                                                                        current.output_dir,
                                                                        current.filename_template);

                            if (exported)
                            {
                                ++result->succeeded;
                                result->last_path = *exported;
                                result->saved_files.push_back(*exported);
                            }
                            else
                            {
                                ++result->failed;
                                if (result->first_error.empty())
                                {
                                    result->first_error = exported.error();
                                }
                            }
                        }

                        if (total > 1 && m_sink)
                        {
                            auto progress   = std::make_shared<export_progress>();
                            progress->done  = i + 1;
                            progress->total = total;

                            auto* event = new wxThreadEvent{EVT_EXPORT_PROGRESS};
                            event->SetPayload(progress);
                            wxQueueEvent(m_sink, event);
                        }
                    }
                }
            }
            catch (const std::exception& e)
            {
                if (result->failed == 0)
                {
                    result->failed = 1;
                }
                if (result->first_error.empty())
                {
                    result->first_error = e.what();
                }
            }
            catch (...)
            {
                if (result->failed == 0)
                {
                    result->failed = 1;
                }
                if (result->first_error.empty())
                {
                    result->first_error = "unknown export error";
                }
            }

            if (m_stop.load())
            {
                return;
            }

            if (m_sink)
            {
                auto* event = new wxThreadEvent{EVT_EXPORT_DONE};
                event->SetPayload(result);
                wxQueueEvent(m_sink, event);
            }
        }
    }
}
