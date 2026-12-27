#include "pch.hpp"

#include "opds/opds_server.hpp"

#include "books_cover.hpp"
#include "ui/BookSort.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <ctime>
#include <format>

namespace litrealm::opds
{
    namespace
    {
        constexpr size_t max_connections             = 64;
        constexpr size_t max_pending_worker_jobs     = 128;
        constexpr auto   header_read_timeout         = std::chrono::seconds{5};
        constexpr auto   keep_alive_idle_timeout     = std::chrono::seconds{15};
        constexpr auto   write_stall_timeout         = std::chrono::seconds{30};
        constexpr auto   worker_wait_timeout         = std::chrono::seconds{60};
        constexpr auto   worker_archive_idle_timeout = std::chrono::seconds{5};

        std::string current_iso_utc()
        {
            const auto   now = std::chrono::system_clock::now();
            const time_t t   = std::chrono::system_clock::to_time_t(now);
            std::tm      utc{};
#ifdef _WIN32
            gmtime_s(&utc, &t);
#else
            gmtime_r(&t, &utc);
#endif
            return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z",
                               utc.tm_year + 1900,
                               utc.tm_mon + 1,
                               utc.tm_mday,
                               utc.tm_hour,
                               utc.tm_min,
                               utc.tm_sec);
        }

        bool parse_u32_sv(const std::string_view sv, uint32_t& out) noexcept
        {
            if (sv.empty()) return false;
            const auto res = std::from_chars(sv.data(), sv.data() + sv.size(), out);
            return res.ec == std::errc{} && res.ptr == sv.data() + sv.size();
        }

        bool parse_size_sv(const std::string_view sv, size_t& out) noexcept
        {
            if (sv.empty()) return false;
            const auto res = std::from_chars(sv.data(), sv.data() + sv.size(), out);
            return res.ec == std::errc{} && res.ptr == sv.data() + sv.size();
        }

        std::string trim_query_key(std::string_view sv)
        {
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
            {
                sv.remove_prefix(1);
            }
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
            {
                sv.remove_suffix(1);
            }
            return std::string{sv};
        }

        std::string_view status_feed_title(const std::string_view st) noexcept
        {
            if (st == "fav") return "Favorites";
            if (st == "want") return "Want to read";
            if (st == "reading") return "Reading";
            if (st == "read") return "Read";
            return st;
        }
    }

    headless_options parse_headless_args(const std::vector<std::string>& args)
    {
        headless_options opts;
        bool             saw_opds_option = false;
        bool             after_dashdash  = false;

        for (size_t i = 1; i < args.size(); ++i)
        {
            const std::string_view arg = args[i];
            if (!after_dashdash && arg == "--")
            {
                after_dashdash = true;
                continue;
            }
            if (!after_dashdash && (arg == "-h" || arg == "--help" || arg == "-?"))
            {
                opts.show_help = true;
                opts.error.clear();
                return opts;
            }
            if (!after_dashdash && (arg == "-v" || arg == "--version"))
            {
                opts.show_version = true;
                opts.error.clear();
                return opts;
            }
            if (!after_dashdash && arg == "--headless-opds")
            {
                opts.enabled = true;
                if (i + 1 < args.size() && !args[i + 1].starts_with('-'))
                {
                    opts.inpx_path = litrealm::path_from_utf8(args[++i]);
                }
            }
            else if (!after_dashdash && arg == "--opds-host")
            {
                saw_opds_option = true;
                if (i + 1 >= args.size())
                {
                    opts.error = "missing value for --opds-host";
                    return opts;
                }
                opts.host = args[++i];
            }
            else if (!after_dashdash && arg == "--opds-port")
            {
                saw_opds_option = true;
                if (i + 1 >= args.size())
                {
                    opts.error = "missing value for --opds-port";
                    return opts;
                }
                const std::string_view pv = args[++i];
                uint16_t               p{};
                const auto             res = std::from_chars(pv.data(), pv.data() + pv.size(), p);
                if (res.ec != std::errc{} || res.ptr != pv.data() + pv.size())
                {
                    opts.error = "invalid --opds-port value";
                    return opts;
                }
                opts.port = p;
            }
            else if (!after_dashdash && arg == "--opds-user")
            {
                saw_opds_option = true;
                if (i + 1 >= args.size())
                {
                    opts.error = "missing value for --opds-user";
                    return opts;
                }
                opts.user = args[++i];
            }
            else if (!after_dashdash && arg == "--opds-pass")
            {
                saw_opds_option = true;
                if (i + 1 >= args.size())
                {
                    opts.error = "missing value for --opds-pass";
                    return opts;
                }
                opts.pass = args[++i];
            }
            else if (!after_dashdash && arg.starts_with('-'))
            {
                if (opts.enabled)
                {
                    opts.error = std::format("unknown option: {}", arg);
                    return opts;
                }
            }
            else if (opts.enabled && opts.inpx_path.empty())
            {
                opts.inpx_path = litrealm::path_from_utf8(arg);
            }
        }

        if (saw_opds_option && !opts.enabled && opts.error.empty())
        {
            opts.error = "--opds-* options require --headless-opds";
        }
        return opts;
    }

    std::string format_cli_help(const std::string_view program_name,
                                const std::string_view version,
                                const std::string_view git_revision)
    {
        const std::string_view prog = program_name.empty() ? "LitRealm" : program_name;
        return std::format(
            "LitRealm {} ({}) - Offline INPX book library browser and OPDS 1.2 server\n"
            "\n"
            "Usage:\n"
            "  {} [library.inpx]\n"
            "  {} --headless-opds <library.inpx> [OPDS options]\n"
            "\n"
            "General options:\n"
            "  -h, --help                 Show this help message and exit\n"
            "  -v, --version              Show version information and exit\n"
            "  --verbose                  Enable verbose wxWidgets logging (GUI mode)\n"
            "\n"
            "Headless OPDS 1.2 server options (no GUI or display server required):\n"
            "  --headless-opds <file>     Run OPDS 1.2 server in console mode for <file> (.inpx)\n"
            "  --opds-host <addr>         Bind address (default: 0.0.0.0; 127.0.0.1 for local only)\n"
            "  --opds-port <port>         TCP listen port (default: 8085; 0 for automatic port)\n"
            "  --opds-user <user>         Username for HTTP Basic Auth (optional)\n"
            "  --opds-pass <pass>         Password for HTTP Basic Auth (optional)\n"
            "\n"
            "Portable mode:\n"
            "  Place LitRealm.ini or an empty 'portable' file next to the executable\n"
            "  to store settings, index caches, and user_library.json locally.\n"
            "\n"
            "Examples:\n"
            "  {} /path/to/library.inpx\n"
            "  {} --headless-opds /path/to/library.inpx --opds-port 8085\n"
            "  {} --headless-opds /path/to/library.inpx --opds-host 127.0.0.1 --opds-user reader --opds-pass secret\n",
            version,
            git_revision,
            prog,
            prog,
            prog,
            prog,
            prog);
    }

    opds_server::opds_server() = default;

    opds_server::~opds_server()
    {
        stop();
        m_index_cancel.store(true, std::memory_order_relaxed);
        if (m_index_thread.joinable())
        {
            m_index_thread.join();
        }
    }

    std::shared_ptr<const catalog_snapshot> opds_server::current_catalog() const
    {
        std::lock_guard lock{m_state_mutex};
        return m_catalog;
    }

    std::shared_ptr<const user_library_view> opds_server::current_user_view() const
    {
        std::lock_guard lock{m_state_mutex};
        return m_user_view;
    }

    void opds_server::clear_library()
    {
        m_index_cancel.store(true, std::memory_order_relaxed);
        {
            std::lock_guard lock{m_state_mutex};
            m_catalog.reset();
            ++m_catalog_epoch;
            m_catalog_epoch_atomic.store(m_catalog_epoch, std::memory_order_release);
        }
        {
            std::lock_guard lock{m_jobs_mutex};
            m_jobs.clear();
        }
        {
            std::lock_guard lock{m_done_mutex};
            m_done.clear();
        }
        m_cache.clear();
        // Wake io_loop so any clients currently waiting on stale-epoch worker jobs immediately receive 503.
        m_wakeup.signal();
    }

    void opds_server::set_user_library(std::shared_ptr<const user_library_view> user_view)
    {
        std::lock_guard lock{m_state_mutex};
        m_user_view = std::move(user_view);
    }

    void opds_server::set_library_sync(std::shared_ptr<const book_collection>     collection,
                                       std::shared_ptr<const ui::genre_label_map> genre_labels)
    {
        m_index_cancel.store(true, std::memory_order_relaxed);
        if (m_index_thread.joinable())
        {
            m_index_thread.join();
        }
        if (!collection)
        {
            clear_library();
            return;
        }

        auto built = std::make_shared<opds_index>(build_opds_index(*collection));
        auto snap  = std::make_shared<catalog_snapshot>();
        {
            std::lock_guard lock{m_state_mutex};
            snap->epoch        = ++m_catalog_epoch;
            m_catalog_epoch_atomic.store(m_catalog_epoch, std::memory_order_release);
            snap->collection   = std::move(collection);
            snap->index        = std::move(built);
            snap->genre_labels = std::move(genre_labels);
            snap->updated_iso  = current_iso_utc();
            m_catalog          = snap;
        }
        m_cache.clear();
        m_wakeup.signal();
    }

    void opds_server::set_library_async(std::shared_ptr<const book_collection>     collection,
                                        std::shared_ptr<const ui::genre_label_map> genre_labels)
    {
        clear_library();
        if (m_index_thread.joinable())
        {
            m_index_thread.join();
        }
        if (!collection)
        {
            return;
        }

        m_index_cancel.store(false, std::memory_order_relaxed);
        uint64_t target_epoch = 0;
        {
            std::lock_guard lock{m_state_mutex};
            target_epoch = ++m_catalog_epoch;
            m_catalog_epoch_atomic.store(m_catalog_epoch, std::memory_order_release);
        }

        m_index_thread = std::jthread([this,
                                       collection   = std::move(collection),
                                       genre_labels = std::move(genre_labels),
                                       target_epoch]
        {
            auto built = std::make_shared<opds_index>(build_opds_index(*collection, &m_index_cancel));
            if (m_index_cancel.load(std::memory_order_relaxed))
            {
                return;
            }
            auto snap          = std::make_shared<catalog_snapshot>();
            snap->epoch        = target_epoch;
            snap->collection   = std::move(collection);
            snap->index        = std::move(built);
            snap->genre_labels = std::move(genre_labels);
            snap->updated_iso  = current_iso_utc();

            std::lock_guard lock{m_state_mutex};
            if (m_catalog_epoch == target_epoch)
            {
                m_catalog = std::move(snap);
            }
        });
    }

    std::expected<uint16_t, std::string> opds_server::start(opds_config config)
    {
        if (m_running.load(std::memory_order_relaxed))
        {
            return m_bound_port.load(std::memory_order_relaxed);
        }
        if (!m_runtime.ok())
        {
            return std::unexpected{"socket subsystem initialization failed"};
        }

        if (config.offered_formats.empty())
        {
            config.offered_formats = {export_format::epub3, export_format::fb2_zip, export_format::original};
        }

        if (const auto w = m_wakeup.open(); !w)
        {
            return std::unexpected{std::format("wakeup channel failed: {}", w.error())};
        }

        uint16_t actual_port = 0;
        auto     listen_res  = create_listen_socket(config.bind_host, config.port, actual_port);
        if (!listen_res)
        {
            m_wakeup.close();
            return std::unexpected{listen_res.error()};
        }

        {
            std::lock_guard lock{m_state_mutex};
            m_config = std::move(config);
        }

        {
            std::lock_guard lock{m_jobs_mutex};
            m_jobs.clear();
        }
        {
            std::lock_guard lock{m_done_mutex};
            m_done.clear();
        }

        m_listen_fd = *listen_res;
        m_bound_port.store(actual_port, std::memory_order_relaxed);
        m_stopping.store(false, std::memory_order_relaxed);
        m_running.store(true, std::memory_order_relaxed);

        const unsigned hw           = std::thread::hardware_concurrency();
        const unsigned worker_count = std::clamp(hw / 2, 2u, 4u);
        m_workers.clear();
        m_workers.reserve(worker_count);
        for (unsigned i = 0; i < worker_count; ++i)
        {
            m_workers.emplace_back([this] { worker_loop(); });
        }

        m_io_thread = std::jthread([this] { io_loop(); });
        return actual_port;
    }

    void opds_server::stop()
    {
        if (!m_running.exchange(false))
        {
            return;
        }

        m_stopping.store(true, std::memory_order_relaxed);
        m_wakeup.signal();

        {
            std::lock_guard lock{m_jobs_mutex};
            m_jobs.clear();
        }
        m_jobs_cv.notify_all();

        if (m_io_thread.joinable())
        {
            m_io_thread.join();
        }
        for (auto& w : m_workers)
        {
            if (w.joinable())
            {
                w.join();
            }
        }
        m_workers.clear();

        if (m_listen_fd != invalid_socket)
        {
            close_socket(m_listen_fd);
            m_listen_fd = invalid_socket;
        }
        m_wakeup.close();

        {
            std::lock_guard lock{m_jobs_mutex};
            m_jobs.clear();
        }
        {
            std::lock_guard lock{m_done_mutex};
            m_done.clear();
        }
        m_cache.clear();

        m_bound_port.store(0, std::memory_order_relaxed);
        m_active_downloads.store(0, std::memory_order_relaxed);
    }

    bool opds_server::is_running() const noexcept
    {
        return m_running.load(std::memory_order_relaxed);
    }

    uint16_t opds_server::bound_port() const noexcept
    {
        return m_bound_port.load(std::memory_order_relaxed);
    }

    opds_stats_snapshot opds_server::stats() const noexcept
    {
        return opds_stats_snapshot{
            .running          = m_running.load(std::memory_order_relaxed),
            .bound_port       = m_bound_port.load(std::memory_order_relaxed),
            .total_requests   = m_total_requests.load(std::memory_order_relaxed),
            .active_downloads = m_active_downloads.load(std::memory_order_relaxed),
            .cache_hits       = m_cache.hits(),
            .cache_misses     = m_cache.misses(),
        };
    }

    void opds_server::post_completion(completed_response resp)
    {
        {
            std::lock_guard lock{m_done_mutex};
            m_done.push_back(std::move(resp));
        }
        m_wakeup.signal();
    }

    void opds_server::worker_loop()
    {
        // Local stack-scoped archive cache (NOT thread_local, avoiding MinGW thread_local destructor bugs).
        // Closed on epoch change or after 5s of idle so Windows never keeps .zip archives locked.
        export_archive_cache local_archive_cache;
        uint64_t             local_epoch = 0;

        for (;;)
        {
            worker_job job;
            {
                std::unique_lock lock{m_jobs_mutex};
                if (m_jobs.empty() && !m_stopping.load(std::memory_order_relaxed))
                {
                    if (!m_jobs_cv.wait_for(lock, worker_archive_idle_timeout, [this]
                    {
                        return m_stopping.load(std::memory_order_relaxed) || !m_jobs.empty();
                    }))
                    {
                        // Idle timeout: release any open .zip handle immediately.
                        local_archive_cache.clear();
                        continue;
                    }
                }
                if (m_stopping.load(std::memory_order_relaxed))
                {
                    local_archive_cache.clear();
                    return;
                }
                if (m_jobs.empty())
                {
                    continue;
                }
                job = std::move(m_jobs.front());
                m_jobs.pop_front();
            }

            if (m_stopping.load(std::memory_order_relaxed))
            {
                local_archive_cache.clear();
                return;
            }

            execute_worker_job(job, local_archive_cache, local_epoch);
        }
    }

    void opds_server::execute_worker_job(const worker_job&     job,
                                         export_archive_cache& archive_cache,
                                         uint64_t&             cache_epoch)
    {
        const auto snapshot_stale = [&]()
        {
            std::lock_guard lock{m_state_mutex};
            return !m_catalog || m_catalog->epoch != job.snap->epoch;
        };

        if (!job.snap || !job.snap->collection || snapshot_stale())
        {
            post_completion(completed_response{
                .conn_id    = job.conn_id,
                .wire       = build_simple_response(503,
                                                    "text/plain; charset=utf-8",
                                                    "Library is loading",
                                                    job.head_only,
                                                    job.keep_alive,
                                                    {{"Retry-After", "2"}}),
                .keep_alive = job.keep_alive,
            });
            return;
        }

        if (cache_epoch != job.snap->epoch)
        {
            archive_cache.clear();
            cache_epoch = job.snap->epoch;
        }

        try
        {
            if (job.kind == worker_job_kind::download)
            {
                const auto bit = job.snap->collection->data.find(job.libid);
                if (bit == job.snap->collection->data.end() || bit->second.is_deleted)
                {
                    post_completion(completed_response{
                        .conn_id    = job.conn_id,
                        .wire       = build_simple_response(404, "text/plain; charset=utf-8", "Book not found", job.head_only, job.keep_alive),
                        .keep_alive = job.keep_alive,
                    });
                    return;
                }

                const auto&          book = bit->second;
                const book_cache_key key{job.snap->epoch, job.libid, job.format};

                auto blob = m_cache.get_book(key);
                if (!blob)
                {
                    blob = m_book_flight.execute(key, [&]() -> std::shared_ptr<const cached_book_blob>
                    {
                        if (auto again = m_cache.get_book(key))
                        {
                            return again;
                        }

                        auto built = std::make_shared<cached_book_blob>();
                        if (classify_export(book, job.format) == export_compatibility::unsupported)
                        {
                            built->ok          = false;
                            built->http_status = 404;
                            built->error       = "Format not supported for this book";
                            return built;
                        }

                        const std::string inner_stem = std::format("book-{}", book.unique_id);
                        auto              rendered   = render_book_bytes(
                            *job.snap->collection,
                            book,
                            job.format,
                            inner_stem,
                            &archive_cache,
                            opds_cache::max_delivery_book_bytes,
                            &m_stopping);

                        if (!rendered)
                        {
                            const bool too_large = rendered.error().find("exceeds maximum allowed size") != std::string::npos
                                                || rendered.error().find("size limit") != std::string::npos;
                            built->ok          = false;
                            built->http_status = too_large ? 413 : 500;
                            built->error       = rendered.error();
                            return built;
                        }

                        built->ok                  = true;
                        built->http_status         = 200;
                        built->bytes               = std::move(*rendered);
                        built->mime                = resolve_download_mime(book, job.format);
                        built->content_disposition = format_content_disposition(book, job.format);
                        built->etag                = opds_cache::compute_etag(job.snap->epoch,
                                                                              std::format("dl-{}-{}", book.unique_id, static_cast<int>(job.format)),
                                                                              built->bytes);
                        if (!m_stopping.load(std::memory_order_relaxed) && !snapshot_stale())
                        {
                            m_cache.put_book(key, built);
                        }
                        return built;
                    });
                }

                if (!blob || !blob->ok)
                {
                    const int st = blob ? blob->http_status : 500;
                    post_completion(completed_response{
                        .conn_id    = job.conn_id,
                        .wire       = build_simple_response(st,
                                                            "text/plain; charset=utf-8",
                                                            blob ? blob->error : "Export error",
                                                            job.head_only,
                                                            job.keep_alive),
                        .keep_alive = job.keep_alive,
                    });
                    return;
                }
                if (snapshot_stale())
                {
                    post_completion(completed_response{
                        .conn_id    = job.conn_id,
                        .wire       = build_simple_response(503, "text/plain; charset=utf-8", "Library is loading", job.head_only, job.keep_alive, {{"Retry-After", "2"}}),
                        .keep_alive = job.keep_alive,
                    });
                    return;
                }

                http_response_spec spec;
                spec.status        = 200;
                spec.content_type  = blob->mime;
                spec.etag          = blob->etag;
                spec.accept_ranges = true;
                spec.body          = blob->bytes;
                spec.body_owner    = blob;
                spec.head_only     = job.head_only;
                spec.keep_alive    = job.keep_alive;
                spec.extra_headers = {{"Content-Disposition",
                                       blob->content_disposition.empty()
                                           ? format_content_disposition(book, job.format)
                                           : blob->content_disposition}};

                post_completion(completed_response{
                    .conn_id     = job.conn_id,
                    .wire        = build_http_response(spec, job.if_none_match, job.range_header, job.if_range),
                    .keep_alive  = job.keep_alive,
                    .is_download = true,
                });
                return;
            }

            if (job.kind == worker_job_kind::cover)
            {
                const auto bit = job.snap->collection->data.find(job.libid);
                if (bit == job.snap->collection->data.end() || bit->second.is_deleted || !book_supports_cover(bit->second))
                {
                    post_completion(completed_response{
                        .conn_id    = job.conn_id,
                        .wire       = build_simple_response(404, "text/plain; charset=utf-8", "Cover not found", job.head_only, job.keep_alive),
                        .keep_alive = job.keep_alive,
                    });
                    return;
                }

                const auto&           book = bit->second;
                const cover_cache_key key{job.snap->epoch, job.libid};

                auto blob = m_cache.get_cover(key);
                if (!blob)
                {
                    blob = m_cover_flight.execute(key, [&]() -> std::shared_ptr<const cached_cover_blob>
                    {
                        if (auto again = m_cache.get_cover(key))
                        {
                            return again;
                        }

                        auto built = std::make_shared<cached_cover_blob>();
                        auto bytes = extract_cover(*job.snap->collection, book, &archive_cache, &m_stopping);
                        if (bytes && !bytes->empty())
                        {
                            built->found = true;
                            built->bytes = std::move(*bytes);
                            built->mime  = opds_cache::detect_image_mime(built->bytes);
                            built->etag  = opds_cache::compute_etag(job.snap->epoch,
                                                                    std::format("cov-{}", book.unique_id),
                                                                    built->bytes);
                            if (!m_stopping.load(std::memory_order_relaxed) && !snapshot_stale())
                            {
                                m_cache.put_cover(key, built);
                            }
                        }
                        else if (bytes)
                        {
                            built->found = false; // Confirmed coverless book: negative cache entry (404).
                            if (!m_stopping.load(std::memory_order_relaxed) && !snapshot_stale())
                            {
                                m_cache.put_cover(key, built);
                            }
                        }
                        else
                        {
                            built->found = false; // Transient extraction error: do not cache a negative result.
                        }
                        return built;
                    });
                }

                if (snapshot_stale())
                {
                    post_completion(completed_response{
                        .conn_id    = job.conn_id,
                        .wire       = build_simple_response(503, "text/plain; charset=utf-8", "Library is loading", job.head_only, job.keep_alive, {{"Retry-After", "2"}}),
                        .keep_alive = job.keep_alive,
                    });
                    return;
                }
                if (!blob || !blob->found)
                {
                    post_completion(completed_response{
                        .conn_id    = job.conn_id,
                        .wire       = build_simple_response(404, "text/plain; charset=utf-8", "Cover not found", job.head_only, job.keep_alive),
                        .keep_alive = job.keep_alive,
                    });
                    return;
                }

                http_response_spec spec;
                spec.status        = 200;
                spec.content_type  = blob->mime;
                spec.etag          = blob->etag;
                spec.accept_ranges = true;
                spec.body          = blob->bytes;
                spec.body_owner    = blob;
                spec.head_only     = job.head_only;
                spec.keep_alive    = job.keep_alive;
                spec.extra_headers = {{"Cache-Control", "public, max-age=86400"}};

                post_completion(completed_response{
                    .conn_id    = job.conn_id,
                    .wire       = build_http_response(spec, job.if_none_match, job.range_header, job.if_range),
                    .keep_alive = job.keep_alive,
                });
                return;
            }

            if (job.kind == worker_job_kind::search)
            {
                const uint64_t         u_epoch = job.user_view ? job.user_view->epoch : 0;
                const search_cache_key key{job.snap->epoch, u_epoch, trim_query_key(job.search_query)};

                auto ids = m_cache.get_search(key);
                if (!ids)
                {
                    const auto found = job.snap->collection->search(job.search_query,
                                                                    {.filter             = books_filter::active,
                                                                     .cancel             = &m_stopping,
                                                                     .allow_short_tokens = true,
                                                                     .user_data          = job.user_view});
                    if (m_stopping.load(std::memory_order_relaxed) || snapshot_stale())
                    {
                        if (!m_stopping.load(std::memory_order_relaxed))
                        {
                            post_completion(completed_response{
                                .conn_id    = job.conn_id,
                                .wire       = build_simple_response(503, "text/plain; charset=utf-8", "Library is loading", job.head_only, job.keep_alive, {{"Retry-After", "2"}}),
                                .keep_alive = job.keep_alive,
                            });
                        }
                        return;
                    }
                    std::vector<const book_item*> ptrs;
                    ptrs.reserve(found.size());
                    for (const auto& ref : found)
                    {
                        ptrs.push_back(&ref.get());
                    }
                    ui::sort_books(ptrs, {.column = ui::sort_column::author, .ascending = true}, &m_stopping);
                    if (m_stopping.load(std::memory_order_relaxed) || snapshot_stale())
                    {
                        if (!m_stopping.load(std::memory_order_relaxed))
                        {
                            post_completion(completed_response{
                                .conn_id    = job.conn_id,
                                .wire       = build_simple_response(503, "text/plain; charset=utf-8", "Library is loading", job.head_only, job.keep_alive, {{"Retry-After", "2"}}),
                                .keep_alive = job.keep_alive,
                            });
                        }
                        return;
                    }

                    auto vec = std::make_shared<std::vector<book_item::book_id>>();
                    vec->reserve(ptrs.size());
                    for (const auto* b : ptrs)
                    {
                        vec->push_back(b->unique_id);
                    }
                    m_cache.put_search(key, vec);
                    ids = std::move(vec);
                }

                std::vector<export_format> offered;
                {
                    std::lock_guard lock{m_state_mutex};
                    offered = m_config.offered_formats;
                }

                const std::string base = "/opds/search?q=" + percent_encode_segment(job.search_query);
                const std::string xml  = render_acquisition_feed(
                    *job.snap,
                    "urn:litrealm:opds:search:" + job.search_query,
                    "Search: " + job.search_query,
                    base,
                    *ids,
                    job.page,
                    offered,
                    true);

                if (snapshot_stale())
                {
                    post_completion(completed_response{
                        .conn_id    = job.conn_id,
                        .wire       = build_simple_response(503, "text/plain; charset=utf-8", "Library is loading", job.head_only, job.keep_alive, {{"Retry-After", "2"}}),
                        .keep_alive = job.keep_alive,
                    });
                    return;
                }
                post_completion(completed_response{
                    .conn_id    = job.conn_id,
                    .wire       = build_simple_response(200,
                                                        "application/atom+xml;profile=opds-catalog;kind=acquisition;charset=utf-8",
                                                        xml,
                                                        job.head_only,
                                                        job.keep_alive),
                    .keep_alive = job.keep_alive,
                });
            }
        }
        catch (const std::exception& e)
        {
            post_completion(completed_response{
                .conn_id    = job.conn_id,
                .wire       = build_simple_response(500, "text/plain; charset=utf-8", e.what(), job.head_only, job.keep_alive),
                .keep_alive = job.keep_alive,
            });
        }
        catch (...)
        {
            post_completion(completed_response{
                .conn_id    = job.conn_id,
                .wire       = build_simple_response(500, "text/plain; charset=utf-8", "internal error", job.head_only, job.keep_alive),
                .keep_alive = job.keep_alive,
            });
        }
    }

    void opds_server::io_loop()
    {
        enum class conn_state
        {
            reading_header,
            waiting_worker,
            writing_response,
            keep_alive_idle,
        };

        struct client_conn
        {
            uint64_t                              id{};
            native_socket_t                       fd{invalid_socket};
            conn_state                            state{conn_state::reading_header};
            std::string                           read_buf;
            http_wire_response                    response;
            size_t                                header_sent{};
            size_t                                body_sent{};
            bool                                  keep_alive{true};
            bool                                  counting_download{};
            uint64_t                              waiting_epoch{};
            bool                                  waiting_head_only{};
            bool                                  waiting_keep_alive{true};
            std::chrono::steady_clock::time_point state_since;
            std::chrono::steady_clock::time_point last_progress;
        };

        std::vector<client_conn> conns;
        conns.reserve(max_connections);

        auto close_conn = [&](client_conn& c)
        {
            if (c.counting_download)
            {
                m_active_downloads.fetch_sub(1, std::memory_order_relaxed);
                c.counting_download = false;
            }
            if (c.id != 0)
            {
                std::lock_guard lock{m_jobs_mutex};
                std::erase_if(m_jobs, [&](const worker_job& job) { return job.conn_id == c.id; });
            }
            close_socket(c.fd);
            c.fd      = invalid_socket;
            c.response = {};
        };

        auto begin_writing = [&](client_conn& c, http_wire_response wire, const bool keep_alive, const bool is_dl)
        {
            c.response      = std::move(wire);
            c.header_sent   = 0;
            c.body_sent     = 0;
            c.keep_alive    = keep_alive;
            c.state         = conn_state::writing_response;
            c.state_since   = std::chrono::steady_clock::now();
            c.last_progress = c.state_since;
            if (is_dl && !c.counting_download)
            {
                c.counting_download = true;
                m_active_downloads.fetch_add(1, std::memory_order_relaxed);
            }
        };

        auto enqueue_job = [&](worker_job job) -> bool
        {
            {
                std::lock_guard lock{m_jobs_mutex};
                if (m_jobs.size() >= max_pending_worker_jobs)
                {
                    return false;
                }
                m_jobs.push_back(std::move(job));
            }
            m_jobs_cv.notify_one();
            return true;
        };

        auto dispatch_request = [&](client_conn& c, const std::string_view header_block)
        {
            m_total_requests.fetch_add(1, std::memory_order_relaxed);
            const http_request req = parse_http_request(header_block);
            const bool         head_only = (req.method == "HEAD");

            if (req.parse_error_status != 0)
            {
                std::vector<std::pair<std::string, std::string>> hdrs;
                if (req.parse_error_status == 405)
                {
                    hdrs.emplace_back("Allow", "GET, HEAD");
                }
                begin_writing(c,
                              build_simple_response(req.parse_error_status, "text/plain; charset=utf-8", "Error", head_only, false, std::move(hdrs)),
                              false,
                              false);
                return;
            }

            opds_config cfg;
            {
                std::lock_guard lock{m_state_mutex};
                cfg = m_config;
            }

            // Basic Auth enforced on EVERY route (including /, /opds/opensearch.xml, /opds/cover/*).
            if (!verify_basic_auth(req.authorization, cfg.username, cfg.password))
            {
                begin_writing(c,
                              build_simple_response(401,
                                                    "text/plain; charset=utf-8",
                                                    "Unauthorized",
                                                    head_only,
                                                    req.keep_alive,
                                                    {{"WWW-Authenticate", "Basic realm=\"LitRealm OPDS\""}}),
                              req.keep_alive,
                              false);
                return;
            }

            // Root redirect works even before checking catalog subroutes.
            if (req.segments.empty())
            {
                begin_writing(c,
                              build_simple_response(302,
                                                    "text/plain; charset=utf-8",
                                                    "",
                                                    head_only,
                                                    req.keep_alive,
                                                    {{"Location", "/opds"}}),
                              req.keep_alive,
                              false);
                return;
            }

            if (req.segments[0] != "opds")
            {
                begin_writing(c,
                              build_simple_response(404, "text/plain; charset=utf-8", "Not found", head_only, req.keep_alive),
                              req.keep_alive,
                              false);
                return;
            }

            const auto snap      = current_catalog();
            const auto user_view = current_user_view();

            if (!snap || !snap->collection || !snap->index)
            {
                begin_writing(c,
                              build_simple_response(503,
                                                    "text/plain; charset=utf-8",
                                                    "Library is loading or not open",
                                                    head_only,
                                                    req.keep_alive,
                                                    {{"Retry-After", "2"}}),
                              req.keep_alive,
                              false);
                return;
            }

            constexpr std::string_view mime_nav = "application/atom+xml;profile=opds-catalog;kind=navigation;charset=utf-8";
            constexpr std::string_view mime_acq = "application/atom+xml;profile=opds-catalog;kind=acquisition;charset=utf-8";

            // 1. GET /opds
            if (req.segments.size() == 1)
            {
                const std::string xml = render_root_feed(*snap, user_view.get());
                begin_writing(c, build_simple_response(200, mime_nav, xml, head_only, req.keep_alive), req.keep_alive, false);
                return;
            }

            const std::string_view route = req.segments[1];

            // 2. GET /opds/opensearch.xml
            if (route == "opensearch.xml" && req.segments.size() == 2)
            {
                const std::string fallback = std::format("127.0.0.1:{}", m_bound_port.load(std::memory_order_relaxed));
                const std::string safe_h   = sanitize_host_header(req.host, fallback);
                const std::string title    = snap->collection->collection_name.empty() ? "LitRealm" : snap->collection->collection_name;
                const std::string xml      = render_opensearch_xml(safe_h, title);
                begin_writing(c,
                              build_simple_response(200, "application/opensearchdescription+xml; charset=utf-8", xml, head_only, req.keep_alive),
                              req.keep_alive,
                              false);
                return;
            }

            // 3. GET /opds/recent
            if (route == "recent" && req.segments.size() == 2)
            {
                const std::string xml = render_acquisition_feed(*snap,
                                                                "urn:litrealm:opds:recent",
                                                                "Recent Books",
                                                                "/opds/recent",
                                                                snap->index->recent_books,
                                                                req.page_param(),
                                                                cfg.offered_formats);
                begin_writing(c, build_simple_response(200, mime_acq, xml, head_only, req.keep_alive), req.keep_alive, false);
                return;
            }

            // 4. GET /opds/genres and /opds/genres/<group>
            if (route == "genres")
            {
                if (req.segments.size() == 2)
                {
                    const std::string xml = render_genres_root_feed(*snap);
                    begin_writing(c, build_simple_response(200, mime_nav, xml, head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }
                if (req.segments.size() == 3)
                {
                    const std::string xml = render_genre_group_feed(*snap, req.segments[2]);
                    if (xml.empty())
                    {
                        begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Genre group not found", head_only, req.keep_alive), req.keep_alive, false);
                    }
                    else
                    {
                        begin_writing(c, build_simple_response(200, mime_nav, xml, head_only, req.keep_alive), req.keep_alive, false);
                    }
                    return;
                }
            }

            // 5. GET /opds/genre/<code>
            if (route == "genre" && req.segments.size() == 3)
            {
                const auto it = snap->index->genre_lookup.find(req.segments[2]);
                if (it == snap->index->genre_lookup.end())
                {
                    begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Genre not found", head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }
                const auto& b = snap->index->genre_buckets[it->second];
                std::string title = b.display;
                if (snap->genre_labels)
                {
                    if (const auto lit = snap->genre_labels->find(b.key); lit != snap->genre_labels->end() && !lit->second.empty())
                    {
                        title = lit->second;
                    }
                }
                const std::string xml = render_acquisition_feed(*snap,
                                                                "urn:litrealm:opds:genre:" + b.key,
                                                                title,
                                                                "/opds/genre/" + percent_encode_segment(b.key),
                                                                snap->index->slice_genre(it->second),
                                                                req.page_param(),
                                                                cfg.offered_formats);
                begin_writing(c, build_simple_response(200, mime_acq, xml, head_only, req.keep_alive), req.keep_alive, false);
                return;
            }

            // 6. GET /opds/authors, /opds/authors/prefix/<p>, /opds/author/<id>
            if (route == "authors")
            {
                if (req.segments.size() == 2)
                {
                    const std::string xml = render_authors_root_feed(*snap);
                    begin_writing(c, build_simple_response(200, mime_nav, xml, head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }
                if ((req.segments.size() == 4 || req.segments.size() == 5) && req.segments[2] == "prefix")
                {
                    const std::string_view p2  = (req.segments.size() == 5) ? std::string_view{req.segments[4]} : std::string_view{};
                    const std::string      xml = render_authors_prefix_feed(*snap, req.segments[3], req.page_param(), p2);
                    if (xml.empty())
                    {
                        begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Prefix not found", head_only, req.keep_alive), req.keep_alive, false);
                    }
                    else
                    {
                        begin_writing(c, build_simple_response(200, mime_nav, xml, head_only, req.keep_alive), req.keep_alive, false);
                    }
                    return;
                }
            }
            if (route == "author" && req.segments.size() == 3)
            {
                size_t idx = 0;
                if (!parse_size_sv(req.segments[2], idx) || idx >= snap->index->author_buckets.size())
                {
                    begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Author not found", head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }
                const auto&       b   = snap->index->author_buckets[idx];
                const std::string xml = render_acquisition_feed(*snap,
                                                                std::format("urn:litrealm:opds:author:{}", idx),
                                                                b.display,
                                                                std::format("/opds/author/{}", idx),
                                                                snap->index->slice_author(idx),
                                                                req.page_param(),
                                                                cfg.offered_formats);
                begin_writing(c, build_simple_response(200, mime_acq, xml, head_only, req.keep_alive), req.keep_alive, false);
                return;
            }

            // 7. GET /opds/series, /opds/series/prefix/<p>, /opds/series/<id>
            if (route == "series")
            {
                if (req.segments.size() == 2)
                {
                    const std::string xml = render_series_root_feed(*snap);
                    begin_writing(c, build_simple_response(200, mime_nav, xml, head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }
                if ((req.segments.size() == 4 || req.segments.size() == 5) && req.segments[2] == "prefix")
                {
                    const std::string_view p2  = (req.segments.size() == 5) ? std::string_view{req.segments[4]} : std::string_view{};
                    const std::string      xml = render_series_prefix_feed(*snap, req.segments[3], req.page_param(), p2);
                    if (xml.empty())
                    {
                        begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Prefix not found", head_only, req.keep_alive), req.keep_alive, false);
                    }
                    else
                    {
                        begin_writing(c, build_simple_response(200, mime_nav, xml, head_only, req.keep_alive), req.keep_alive, false);
                    }
                    return;
                }
                if (req.segments.size() == 3)
                {
                    size_t idx = 0;
                    if (!parse_size_sv(req.segments[2], idx) || idx >= snap->index->series_buckets.size())
                    {
                        begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Series not found", head_only, req.keep_alive), req.keep_alive, false);
                        return;
                    }
                    const auto&       b   = snap->index->series_buckets[idx];
                    const std::string xml = render_acquisition_feed(*snap,
                                                                    std::format("urn:litrealm:opds:series:{}", idx),
                                                                    b.display,
                                                                    std::format("/opds/series/{}", idx),
                                                                    snap->index->slice_series(idx),
                                                                    req.page_param(),
                                                                    cfg.offered_formats);
                    begin_writing(c, build_simple_response(200, mime_acq, xml, head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }
            }

            // 8. GET /opds/shelves, /opds/shelf/<name>, /opds/status/<want|reading|read|fav>
            if (route == "shelves" && req.segments.size() == 2)
            {
                const std::string xml = render_shelves_root_feed(*snap, user_view.get());
                begin_writing(c, build_simple_response(200, mime_nav, xml, head_only, req.keep_alive), req.keep_alive, false);
                return;
            }
            if (route == "shelf" && req.segments.size() == 3)
            {
                const std::string               shelf_name = req.segments[2];
                const std::string               norm_shelf = book_index::normalize(shelf_name);
                std::vector<book_item::book_id> ids;
                if (user_view)
                {
                    for (const auto& [id, e] : user_view->entries)
                    {
                        const auto bit = snap->collection->data.find(id);
                        if (bit == snap->collection->data.end() || bit->second.is_deleted) continue;
                        for (const auto& s : e.shelves)
                        {
                            if (book_index::normalize(s) == norm_shelf)
                            {
                                ids.push_back(id);
                                break;
                            }
                        }
                    }
                }
                std::ranges::sort(ids);
                const std::string xml = render_acquisition_feed(*snap,
                                                                "urn:litrealm:opds:shelf:" + shelf_name,
                                                                shelf_name,
                                                                "/opds/shelf/" + percent_encode_segment(shelf_name),
                                                                ids,
                                                                req.page_param(),
                                                                cfg.offered_formats);
                begin_writing(c, build_simple_response(200, mime_acq, xml, head_only, req.keep_alive), req.keep_alive, false);
                return;
            }
            if (route == "status" && req.segments.size() == 3)
            {
                const std::string_view          st = req.segments[2];
                std::vector<book_item::book_id> ids;
                if (st != "fav" && st != "want" && st != "reading" && st != "read")
                {
                    begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Unknown status", head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }
                if (user_view)
                {
                    for (const auto& [id, e] : user_view->entries)
                    {
                        const auto bit = snap->collection->data.find(id);
                        if (bit == snap->collection->data.end() || bit->second.is_deleted) continue;
                        const bool match = (st == "fav" && e.favorite)
                                        || (st == "want" && e.status == reading_status::want)
                                        || (st == "reading" && e.status == reading_status::reading)
                                        || (st == "read" && e.status == reading_status::read);
                        if (match) ids.push_back(id);
                    }
                }
                std::ranges::sort(ids);
                const std::string xml = render_acquisition_feed(*snap,
                                                                "urn:litrealm:opds:status:" + std::string{st},
                                                                status_feed_title(st),
                                                                "/opds/status/" + std::string{st},
                                                                ids,
                                                                req.page_param(),
                                                                cfg.offered_formats);
                begin_writing(c, build_simple_response(200, mime_acq, xml, head_only, req.keep_alive), req.keep_alive, false);
                return;
            }

            // 9. GET /opds/search?q=...&page=N (fast-path on Search LRU hit, worker pool on miss)
            if (route == "search" && req.segments.size() == 2)
            {
                const std::string q{req.query_param("q").value_or("")};
                if (q.empty())
                {
                    const std::string xml = render_acquisition_feed(*snap,
                                                                    "urn:litrealm:opds:search:empty",
                                                                    "Search",
                                                                    "/opds/search?q=",
                                                                    {},
                                                                    1,
                                                                    cfg.offered_formats,
                                                                    true);
                    begin_writing(c, build_simple_response(200, mime_acq, xml, head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }

                const uint64_t         u_epoch = user_view ? user_view->epoch : 0;
                const search_cache_key key{snap->epoch, u_epoch, trim_query_key(q)};
                if (auto cached_ids = m_cache.get_search(key))
                {
                    const std::string base = "/opds/search?q=" + percent_encode_segment(q);
                    const std::string xml  = render_acquisition_feed(*snap,
                                                                     "urn:litrealm:opds:search:" + q,
                                                                     "Search: " + q,
                                                                     base,
                                                                     *cached_ids,
                                                                     req.page_param(),
                                                                     cfg.offered_formats,
                                                                     true);
                    begin_writing(c, build_simple_response(200, mime_acq, xml, head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }

                if (!enqueue_job(worker_job{
                        .conn_id      = c.id,
                        .kind         = worker_job_kind::search,
                        .snap         = snap,
                        .user_view    = user_view,
                        .search_query = q,
                        .page         = req.page_param(),
                        .head_only    = head_only,
                        .keep_alive   = req.keep_alive,
                    }))
                {
                    begin_writing(c, build_simple_response(503, "text/plain; charset=utf-8", "Server busy", head_only, req.keep_alive, {{"Retry-After", "1"}}), req.keep_alive, false);
                    return;
                }
                c.state              = conn_state::waiting_worker;
                c.waiting_epoch      = snap->epoch;
                c.waiting_head_only  = head_only;
                c.waiting_keep_alive = req.keep_alive;
                c.state_since        = std::chrono::steady_clock::now();
                return;
            }

            // 10. GET /opds/cover/<libid> (fast-path on Cover LRU hit — including negative 404! — worker pool on miss)
            if (route == "cover" && req.segments.size() == 3)
            {
                uint32_t libid = 0;
                if (!parse_u32_sv(req.segments[2], libid))
                {
                    begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Invalid book id", head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }

                const cover_cache_key key{snap->epoch, libid};
                if (auto cached = m_cache.get_cover(key))
                {
                    if (!cached->found)
                    {
                        begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Cover not found", head_only, req.keep_alive), req.keep_alive, false);
                        return;
                    }
                    http_response_spec spec;
                    spec.status        = 200;
                    spec.content_type  = cached->mime;
                    spec.etag          = cached->etag;
                    spec.accept_ranges = true;
                    spec.body          = cached->bytes;
                    spec.body_owner    = cached;
                    spec.head_only     = head_only;
                    spec.keep_alive    = req.keep_alive;
                    spec.extra_headers = {{"Cache-Control", "public, max-age=86400"}};
                    begin_writing(c, build_http_response(spec, req.if_none_match, req.range, req.if_range), req.keep_alive, false);
                    return;
                }

                if (!enqueue_job(worker_job{
                        .conn_id       = c.id,
                        .kind          = worker_job_kind::cover,
                        .snap          = snap,
                        .libid         = libid,
                        .if_none_match = req.if_none_match,
                        .if_range      = req.if_range,
                        .range_header  = req.range,
                        .head_only     = head_only,
                        .keep_alive    = req.keep_alive,
                    }))
                {
                    begin_writing(c, build_simple_response(503, "text/plain; charset=utf-8", "Server busy", head_only, req.keep_alive, {{"Retry-After", "1"}}), req.keep_alive, false);
                    return;
                }
                c.state              = conn_state::waiting_worker;
                c.waiting_epoch      = snap->epoch;
                c.waiting_head_only  = head_only;
                c.waiting_keep_alive = req.keep_alive;
                c.state_since        = std::chrono::steady_clock::now();
                return;
            }

            // 11. GET /opds/download/<libid>/<fmt> (fast-path on Conversion LRU hit, worker pool on miss)
            if (route == "download" && req.segments.size() == 4)
            {
                uint32_t libid = 0;
                if (!parse_u32_sv(req.segments[2], libid))
                {
                    begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Invalid book id", head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }

                const auto bit = snap->collection->data.find(libid);
                if (bit == snap->collection->data.end() || bit->second.is_deleted)
                {
                    begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Book not found", head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }

                const std::string_view fmt_key = req.segments[3];
                bool                   known   = false;
                for (const auto& info : export_formats())
                {
                    if (info.key == fmt_key)
                    {
                        known = true;
                        break;
                    }
                }
                if (!known)
                {
                    begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Unknown format", head_only, req.keep_alive), req.keep_alive, false);
                    return;
                }

                const export_format  fmt = parse_export_format(fmt_key);
                const book_cache_key key{snap->epoch, libid, fmt};
                if (auto cached = m_cache.get_book(key); cached && cached->ok)
                {
                    http_response_spec spec;
                    spec.status        = 200;
                    spec.content_type  = cached->mime;
                    spec.etag          = cached->etag;
                    spec.accept_ranges = true;
                    spec.body          = cached->bytes;
                    spec.body_owner    = cached;
                    spec.head_only     = head_only;
                    spec.keep_alive    = req.keep_alive;
                    spec.extra_headers = {{"Content-Disposition",
                                           cached->content_disposition.empty()
                                               ? format_content_disposition(bit->second, fmt)
                                               : cached->content_disposition}};
                    begin_writing(c, build_http_response(spec, req.if_none_match, req.range, req.if_range), req.keep_alive, true);
                    return;
                }

                if (!enqueue_job(worker_job{
                        .conn_id       = c.id,
                        .kind          = worker_job_kind::download,
                        .snap          = snap,
                        .libid         = libid,
                        .format        = fmt,
                        .if_none_match = req.if_none_match,
                        .if_range      = req.if_range,
                        .range_header  = req.range,
                        .head_only     = head_only,
                        .keep_alive    = req.keep_alive,
                    }))
                {
                    begin_writing(c, build_simple_response(503, "text/plain; charset=utf-8", "Server busy", head_only, req.keep_alive, {{"Retry-After", "1"}}), req.keep_alive, false);
                    return;
                }
                c.state              = conn_state::waiting_worker;
                c.waiting_epoch      = snap->epoch;
                c.waiting_head_only  = head_only;
                c.waiting_keep_alive = req.keep_alive;
                c.state_since        = std::chrono::steady_clock::now();
                return;
            }

            begin_writing(c, build_simple_response(404, "text/plain; charset=utf-8", "Not found", head_only, req.keep_alive), req.keep_alive, false);
        };

        std::vector<poll_item> poll_items;
        poll_items.reserve(max_connections + 2);

        while (!m_stopping.load(std::memory_order_relaxed))
        {
            // 1. Drain completed worker responses onto matching live connections.
            {
                std::deque<completed_response> finished;
                {
                    std::lock_guard lock{m_done_mutex};
                    finished.swap(m_done);
                }
                for (auto& done : finished)
                {
                    for (auto& c : conns)
                    {
                        if (c.id == done.conn_id && c.fd != invalid_socket && c.state == conn_state::waiting_worker)
                        {
                            begin_writing(c, std::move(done.wire), done.keep_alive, done.is_download);
                            break;
                        }
                    }
                }
            }

            // 1b. Immediately respond 503 to any client waiting on a worker job invalidated by clear_library/reload.
            const uint64_t live_epoch = m_catalog_epoch_atomic.load(std::memory_order_acquire);
            for (auto& c : conns)
            {
                if (c.fd != invalid_socket && c.state == conn_state::waiting_worker && c.waiting_epoch != live_epoch)
                {
                    begin_writing(c,
                                  build_simple_response(503,
                                                        "text/plain; charset=utf-8",
                                                        "Library is loading",
                                                        c.waiting_head_only,
                                                        c.waiting_keep_alive,
                                                        {{"Retry-After", "2"}}),
                                  c.waiting_keep_alive,
                                  false);
                }
            }

            // 2. Enforce deadlines & purge closed connections.
            const auto now = std::chrono::steady_clock::now();
            for (auto& c : conns)
            {
                if (c.fd == invalid_socket) continue;
                if (c.state == conn_state::reading_header && (now - c.state_since) > header_read_timeout)
                {
                    close_conn(c);
                }
                else if (c.state == conn_state::keep_alive_idle && (now - c.state_since) > keep_alive_idle_timeout)
                {
                    close_conn(c);
                }
                else if (c.state == conn_state::waiting_worker && (now - c.state_since) > worker_wait_timeout)
                {
                    close_conn(c);
                }
                else if (c.state == conn_state::writing_response && (now - c.last_progress) > write_stall_timeout)
                {
                    close_conn(c);
                }
            }
            std::erase_if(conns, [](const client_conn& c) { return c.fd == invalid_socket; });

            // 3. Build poll set: [0] = wakeup, [1] = listen_fd (when under cap), [2..] = connections.
            poll_items.clear();
            poll_items.push_back(poll_item{m_wakeup.poll_fd(), poll_flag_read, 0});
            const bool accept_more = (conns.size() < max_connections);
            if (accept_more)
            {
                poll_items.push_back(poll_item{m_listen_fd, poll_flag_read, 0});
            }
            const size_t conn_poll_base = poll_items.size();
            for (const auto& c : conns)
            {
                uint16_t ev = 0;
                if (c.state == conn_state::reading_header || c.state == conn_state::keep_alive_idle)
                {
                    ev |= poll_flag_read;
                }
                else if (c.state == conn_state::writing_response)
                {
                    ev |= poll_flag_write;
                }
                poll_items.push_back(poll_item{c.fd, ev, 0});
            }

            const int rc = socket_poll(poll_items, 250);
            if (m_stopping.load(std::memory_order_relaxed))
            {
                break;
            }
            if (rc <= 0)
            {
                continue;
            }

            if (poll_items[0].revents & poll_flag_read)
            {
                m_wakeup.drain();
            }

            if (accept_more && (poll_items[1].revents & poll_flag_read))
            {
                while (conns.size() < max_connections)
                {
                    const native_socket_t cfd = accept_nonblocking(m_listen_fd);
                    if (cfd == invalid_socket)
                    {
                        break;
                    }
                    const auto ts = std::chrono::steady_clock::now();
                    conns.push_back(client_conn{
                        .id            = m_next_conn_id++,
                        .fd            = cfd,
                        .state         = conn_state::reading_header,
                        .state_since   = ts,
                        .last_progress = ts,
                    });
                }
            }

            // 4. Service ready client sockets (non-blocking, single-owner).
            const size_t polled_conns = poll_items.size() - conn_poll_base;
            for (size_t i = 0; i < polled_conns; ++i)
            {
                const uint16_t rev = poll_items[conn_poll_base + i].revents;
                if (rev == 0) continue;

                auto& c = conns[i];
                if (c.fd == invalid_socket) continue;

                if (rev & poll_flag_err)
                {
                    close_conn(c);
                    continue;
                }

                if ((c.state == conn_state::reading_header || c.state == conn_state::keep_alive_idle)
                    && (rev & (poll_flag_read | poll_flag_hup)))
                {
                    char      buf[4096];
                    size_t    n  = 0;
                    const auto st = recv_nonblocking(c.fd, buf, sizeof(buf), n);
                    if (st == io_status::ok)
                    {
                        if (c.state == conn_state::keep_alive_idle)
                        {
                            c.state       = conn_state::reading_header;
                            c.state_since = std::chrono::steady_clock::now();
                        }
                        c.read_buf.append(buf, n);
                        if (const size_t end_hdr = c.read_buf.find("\r\n\r\n"); end_hdr != std::string::npos)
                        {
                            if (end_hdr + 2 > max_http_header_size)
                            {
                                begin_writing(c,
                                              build_simple_response(431, "text/plain; charset=utf-8", "Header too large", false, false),
                                              false,
                                              false);
                            }
                            else
                            {
                                const std::string header_block = c.read_buf.substr(0, end_hdr + 2);
                                c.read_buf.erase(0, end_hdr + 4);
                                dispatch_request(c, header_block);
                            }
                        }
                        else if (c.read_buf.size() > max_http_header_size + 4)
                        {
                            begin_writing(c,
                                          build_simple_response(431, "text/plain; charset=utf-8", "Header too large", false, false),
                                          false,
                                          false);
                        }
                    }
                    else if (st == io_status::closed || st == io_status::error)
                    {
                        close_conn(c);
                        continue;
                    }
                }

                if (c.state == conn_state::writing_response && (rev & (poll_flag_write | poll_flag_hup)))
                {
                    while (c.header_sent < c.response.header.size() || c.body_sent < c.response.body.size())
                    {
                        size_t     sent = 0;
                        io_status  st{};
                        if (c.header_sent < c.response.header.size())
                        {
                            st = send_nonblocking(c.fd,
                                                  c.response.header.data() + c.header_sent,
                                                  c.response.header.size() - c.header_sent,
                                                  sent);
                            if (st == io_status::ok)
                            {
                                c.header_sent += sent;
                                c.last_progress = std::chrono::steady_clock::now();
                            }
                        }
                        else
                        {
                            st = send_nonblocking(c.fd,
                                                  reinterpret_cast<const char*>(c.response.body.data()) + c.body_sent,
                                                  c.response.body.size() - c.body_sent,
                                                  sent);
                            if (st == io_status::ok)
                            {
                                c.body_sent += sent;
                                c.last_progress = std::chrono::steady_clock::now();
                            }
                        }
                        if (st == io_status::would_block)
                        {
                            break;
                        }
                        if (st != io_status::ok)
                        {
                            close_conn(c);
                            break;
                        }
                    }

                    if (c.fd != invalid_socket && c.header_sent >= c.response.header.size() && c.body_sent >= c.response.body.size())
                    {
                        if (c.counting_download)
                        {
                            m_active_downloads.fetch_sub(1, std::memory_order_relaxed);
                            c.counting_download = false;
                        }
                        c.response    = {};
                        c.header_sent = 0;
                        c.body_sent   = 0;
                        if (c.keep_alive)
                        {
                            c.state       = conn_state::keep_alive_idle;
                            c.state_since = std::chrono::steady_clock::now();
                            // Handle pipelined request already buffered, if any.
                            if (const size_t end_hdr = c.read_buf.find("\r\n\r\n"); end_hdr != std::string::npos)
                            {
                                if (end_hdr + 2 > max_http_header_size)
                                {
                                    begin_writing(c,
                                                  build_simple_response(431, "text/plain; charset=utf-8", "Header too large", false, false),
                                                  false,
                                                  false);
                                }
                                else
                                {
                                    const std::string header_block = c.read_buf.substr(0, end_hdr + 2);
                                    c.read_buf.erase(0, end_hdr + 4);
                                    dispatch_request(c, header_block);
                                }
                            }
                        }
                        else
                        {
                            close_conn(c);
                        }
                    }
                }
            }
        }

        // Shutdown: immediately close all client sockets cleanly.
        for (auto& c : conns)
        {
            if (c.fd != invalid_socket)
            {
                close_conn(c);
            }
        }
    }
}
