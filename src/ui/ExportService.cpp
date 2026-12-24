#include "pch.hpp"

#include "ui/ExportService.hpp"

#include "books_export.hpp"

#include <unordered_set>

wxDEFINE_EVENT(EVT_EXPORT_PROGRESS, wxThreadEvent);
wxDEFINE_EVENT(EVT_EXPORT_DONE, wxThreadEvent);

namespace ui
{
    namespace
    {
        enum class outcome_status
        {
            pending,
            saved,
            skipped,
            failed,
        };

        struct book_outcome
        {
            outcome_status        status{outcome_status::pending};
            std::filesystem::path path;
            std::string           error;
        };

        struct work_item
        {
            size_t                index{};
            std::filesystem::path target_path;
        };

        std::string dedup_target_key(const std::filesystem::path& target)
        {
            std::string key = litrealm::path_to_utf8(target);
#ifdef _WIN32
            utf8proc_uint8_t* folded = nullptr;
            const auto        len    = utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(key.data()),
                                                    static_cast<utf8proc_ssize_t>(key.size()),
                                                    &folded,
                                                    static_cast<utf8proc_option_t>(UTF8PROC_CASEFOLD));
            if (len >= 0 && folded)
            {
                std::unique_ptr<utf8proc_uint8_t, decltype(&std::free)> guard{folded, &std::free};
                return std::string{reinterpret_cast<const char*>(folded), static_cast<size_t>(len)};
            }
            std::free(folded);
#endif
            return key;
        }

        bool file_or_symlink_exists(const std::filesystem::path& target)
        {
            std::error_code ec;
            const auto      type = std::filesystem::symlink_status(target, ec).type();
            return !ec && (type == std::filesystem::file_type::regular || type == std::filesystem::file_type::symlink);
        }
    }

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
                                     std::string                                      filename_template,
                                     const litrealm::export_format                    format,
                                     const bool                                       transliterate,
                                     const litrealm::conflict_policy                  conflict)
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
            .format            = format,
            .transliterate     = transliterate,
            .conflict          = conflict,
            .open_in_reader    = false,
            .cancel            = std::make_shared<std::atomic<bool>>(false),
        });
        m_condition.notify_one();
    }

    void ExportService::open_book(std::shared_ptr<const litrealm::book_collection> collection,
                                  const litrealm::book_item&                       book,
                                  std::filesystem::path                            open_dir,
                                  const litrealm::export_format                    format)
    {
        if (!collection)
        {
            return;
        }

        // Fall back gracefully to Original when the configured open format does not support this file type (e.g. PDF/DJVU).
        const auto effective_format =
            litrealm::classify_export(book, format) == litrealm::export_compatibility::unsupported
                ? litrealm::export_format::original
                : format;

        // Include format key in the open cache filename so opening as FB2 vs EPUB 3 never collides.
        std::string tpl = std::string{litrealm::default_filename_template};
        if (effective_format != litrealm::export_format::original)
        {
            tpl += "-";
            tpl += litrealm::export_format_key(effective_format);
        }

        std::lock_guard lock{m_mutex};
        m_queue.push_back(export_job{
            .collection        = std::move(collection),
            .books             = {&book},
            .output_dir        = std::move(open_dir),
            .filename_template = std::move(tpl),
            .format            = effective_format,
            .transliterate     = false,
            .conflict          = litrealm::conflict_policy::skip,
            .open_in_reader    = true,
            .cancel            = std::make_shared<std::atomic<bool>>(false),
        });
        m_condition.notify_one();
    }

    void ExportService::cancel_current()
    {
        std::lock_guard lock{m_mutex};
        if (m_active_cancel)
        {
            m_active_cancel->store(true, std::memory_order_relaxed);
            std::erase_if(m_queue, [](const export_job& job) { return !job.open_in_reader; });
            return;
        }

        // If the worker has not picked up the queued batch yet, keep the first queued batch marked
        // cancelled so the worker still emits EVT_EXPORT_DONE(cancelled=true), and drop later ones.
        bool kept_first_batch = false;
        std::erase_if(m_queue, [&](export_job& job)
        {
            if (job.open_in_reader)
            {
                return false;
            }
            if (!kept_first_batch)
            {
                kept_first_batch = true;
                if (job.cancel)
                {
                    job.cancel->store(true, std::memory_order_relaxed);
                }
                return false;
            }
            return true;
        });
    }

    void ExportService::stop()
    {
        {
            std::lock_guard lock{m_mutex};
            m_stop.store(true);
            if (m_active_cancel)
            {
                m_active_cancel->store(true, std::memory_order_relaxed);
            }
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
                m_active_cancel.reset();
                m_condition.wait(lock, [this] { return m_stop.load() || !m_queue.empty(); });

                if (m_stop.load())
                {
                    return;
                }

                current         = std::move(m_queue.front());
                m_queue.pop_front();
                m_active_cancel = current.open_in_reader ? nullptr : current.cancel;
            }

            const auto is_cancelled = [&]() -> bool
            {
                return m_stop.load() || (current.cancel && current.cancel->load(std::memory_order_relaxed));
            };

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
                        const auto  name = litrealm::make_export_filename(book, current.filename_template, current.format);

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
                                const auto exported = litrealm::export_book_to_path(*current.collection,
                                                                                    book,
                                                                                    target,
                                                                                    current.format);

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
                    const size_t                    total = current.books.size();
                    std::vector<book_outcome>       outcomes(total);
                    std::vector<work_item>          work_items;
                    std::unordered_set<std::string> seen_targets;
                    size_t                          done_count = 0;

                    work_items.reserve(total);
                    seen_targets.reserve(total);

                    const litrealm::export_options base_opts{
                        .filename_template = current.filename_template,
                        .format            = current.format,
                        .transliterate     = current.transliterate,
                    };

                    // Step 1: resolve filenames, classify compatibility, apply conflict policy,
                    // and deduplicate identical target paths sequentially before parallel dispatch.
                    for (size_t i = 0; i < total; ++i)
                    {
                        if (is_cancelled())
                        {
                            break;
                        }

                        const auto& book = *current.books[i];
                        const auto  name = litrealm::make_export_filename(book, base_opts);
                        if (!name)
                        {
                            outcomes[i].status = outcome_status::failed;
                            outcomes[i].error  = name.error();
                            ++done_count;
                            continue;
                        }

                        auto              target = current.output_dir / litrealm::path_from_utf8(*name);
                        std::string       key    = dedup_target_key(target);
                        const bool        on_disk = file_or_symlink_exists(target);
                        const bool        in_batch = seen_targets.contains(key);

                        if (current.conflict == litrealm::conflict_policy::skip)
                        {
                            if (on_disk || in_batch)
                            {
                                outcomes[i].status = outcome_status::skipped;
                                outcomes[i].path   = target;
                                ++done_count;
                                continue;
                            }
                            seen_targets.insert(std::move(key));
                        }
                        else if (current.conflict == litrealm::conflict_policy::overwrite)
                        {
                            // Prevent two parallel workers in the same batch from racing on the same target.
                            if (in_batch)
                            {
                                outcomes[i].status = outcome_status::skipped;
                                outcomes[i].path   = target;
                                ++done_count;
                                continue;
                            }
                            seen_targets.insert(std::move(key));
                        }
                        else // auto_rename
                        {
                            if (on_disk || in_batch)
                            {
                                const std::string ext     = litrealm::resolve_export_extension(book, current.format);
                                size_t            counter = 2;
                                while (counter < 100000)
                                {
                                    const auto candidate_rel  = litrealm::append_filename_suffix(*name, ext, counter);
                                    const auto candidate_path = current.output_dir / litrealm::path_from_utf8(candidate_rel);
                                    auto       candidate_key  = dedup_target_key(candidate_path);
                                    if (!file_or_symlink_exists(candidate_path) && !seen_targets.contains(candidate_key))
                                    {
                                        target = candidate_path;
                                        key    = std::move(candidate_key);
                                        break;
                                    }
                                    ++counter;
                                }
                                if (counter >= 100000)
                                {
                                    outcomes[i].status = outcome_status::failed;
                                    outcomes[i].error  = "could not find unique target filename";
                                    ++done_count;
                                    continue;
                                }
                            }
                            seen_targets.insert(std::move(key));
                        }

                        work_items.push_back(work_item{.index = i, .target_path = std::move(target)});
                    }

                    std::mutex progress_mutex;
                    auto emit_progress = [&](const size_t done)
                    {
                        if (total > 1 && m_sink && !is_cancelled())
                        {
                            auto progress   = std::make_shared<export_progress>();
                            progress->done  = done;
                            progress->total = total;

                            auto* event = new wxThreadEvent{EVT_EXPORT_PROGRESS};
                            event->SetPayload(progress);
                            wxQueueEvent(m_sink, event);
                        }
                    };

                    if (done_count > 0 && !is_cancelled())
                    {
                        std::lock_guard lock{progress_mutex};
                        emit_progress(done_count);
                    }

                    // Step 2: execute remaining exports (directly for 1 item, parallel via taskflow for >1).
                    auto run_one = [&](const work_item& item, litrealm::export_archive_cache* cache)
                    {
                        if (is_cancelled())
                        {
                            return;
                        }

                        try
                        {
                            const auto exported = litrealm::export_book_to_path(*current.collection,
                                                                                *current.books[item.index],
                                                                                item.target_path,
                                                                                current.format,
                                                                                cache,
                                                                                current.cancel.get());

                            if (exported)
                            {
                                outcomes[item.index].status = outcome_status::saved;
                                outcomes[item.index].path   = *exported;
                            }
                            else if (!is_cancelled())
                            {
                                outcomes[item.index].status = outcome_status::failed;
                                outcomes[item.index].error  = exported.error();
                            }
                        }
                        catch (const std::exception& e)
                        {
                            outcomes[item.index].status = outcome_status::failed;
                            outcomes[item.index].error  = e.what();
                        }
                        catch (...)
                        {
                            outcomes[item.index].status = outcome_status::failed;
                            outcomes[item.index].error  = "unknown export error";
                        }

                        std::lock_guard lock{progress_mutex};
                        ++done_count;
                        emit_progress(done_count);
                    };

                    if (work_items.size() == 1 && !is_cancelled())
                    {
                        run_one(work_items.front(), nullptr);
                    }
                    else if (work_items.size() > 1 && !is_cancelled())
                    {
                        const size_t hw           = std::max<size_t>(1, std::thread::hardware_concurrency());
                        const size_t worker_count = std::min<size_t>({hw, size_t{8}, work_items.size()});

                        std::vector<litrealm::export_archive_cache> worker_caches(worker_count);
                        tf::Executor                                executor{worker_count};
                        tf::Taskflow                                taskflow;

                        taskflow.for_each_index(size_t{0}, work_items.size(), size_t{1}, [&](const size_t pos)
                        {
                            if (is_cancelled())
                            {
                                return;
                            }
                            const int                       wid   = executor.this_worker_id();
                            litrealm::export_archive_cache* cache =
                                (wid >= 0 && static_cast<size_t>(wid) < worker_caches.size()) ? &worker_caches[static_cast<size_t>(wid)]
                                                                                              : nullptr;
                            run_one(work_items[pos], cache);
                        });

                        executor.run(taskflow).wait();
                    }

                    result->cancelled = current.cancel && current.cancel->load(std::memory_order_relaxed);

                    // Step 3: deterministically merge per-book outcomes in input order.
                    for (const auto& outcome : outcomes)
                    {
                        switch (outcome.status)
                        {
                        case outcome_status::saved:
                            ++result->succeeded;
                            result->last_path = outcome.path;
                            result->saved_files.push_back(outcome.path);
                            break;
                        case outcome_status::skipped:
                            ++result->skipped;
                            result->skipped_files.push_back(outcome.path);
                            break;
                        case outcome_status::failed:
                            ++result->failed;
                            if (result->first_error.empty())
                            {
                                result->first_error = outcome.error;
                            }
                            break;
                        case outcome_status::pending:
                            break;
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
