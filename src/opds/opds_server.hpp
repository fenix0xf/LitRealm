#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_export.hpp"
#include "opds/opds_cache.hpp"
#include "opds/opds_feed.hpp"
#include "opds/single_flight.hpp"
#include "opds/socket_platform.hpp"
#include "ui/Genres.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace litrealm::opds
{
    struct opds_config
    {
        std::string                bind_host{"0.0.0.0"};
        uint16_t                   port{8085};
        std::string                username;
        std::string                password;
        std::vector<export_format> offered_formats{
            export_format::epub3,
            export_format::fb2_zip,
            export_format::original,
        };
    };

    struct opds_stats_snapshot
    {
        bool     running{};
        uint16_t bound_port{};
        uint64_t total_requests{};
        uint32_t active_downloads{};
        uint64_t cache_hits{};
        uint64_t cache_misses{};
    };

    struct headless_options
    {
        bool                  show_help{};
        bool                  show_version{};
        bool                  enabled{};
        std::filesystem::path inpx_path;
        std::string           host{"0.0.0.0"};
        uint16_t              port{8085};
        std::string           user;
        std::string           pass;
        std::string           error;
    };

    [[nodiscard]] headless_options parse_headless_args(const std::vector<std::string>& args);
    [[nodiscard]] std::string      format_cli_help(std::string_view program_name,
                                                   std::string_view version,
                                                   std::string_view git_revision);

    class opds_server
    {
    public:
        opds_server();
        ~opds_server();

        opds_server(const opds_server&)            = delete;
        opds_server& operator=(const opds_server&) = delete;

        [[nodiscard]] std::expected<uint16_t, std::string> start(opds_config config);
        void                                               stop();

        // Replaces the active catalog snapshot asynchronously (builds opds_index off caller thread).
        void set_library_async(std::shared_ptr<const book_collection>     collection,
                               std::shared_ptr<const ui::genre_label_map> genre_labels);
        // Synchronous variant for headless CLI and unit tests.
        void set_library_sync(std::shared_ptr<const book_collection>     collection,
                              std::shared_ptr<const ui::genre_label_map> genre_labels);
        // Signals that library is being reloaded or unloaded -> server returns 503 Retry-After: 2.
        void clear_library();

        // Lightweight atomic swap of ME-2 user view (never rebuilds opds_index!).
        void set_user_library(std::shared_ptr<const user_library_view> user_view);

        [[nodiscard]] bool                is_running() const noexcept;
        [[nodiscard]] uint16_t            bound_port() const noexcept;
        [[nodiscard]] opds_stats_snapshot stats() const noexcept;

    private:
        enum class worker_job_kind
        {
            download,
            cover,
            search,
        };

        struct worker_job
        {
            uint64_t                              conn_id{};
            worker_job_kind                       kind{worker_job_kind::download};
            std::shared_ptr<const catalog_snapshot> snap;
            std::shared_ptr<const user_library_view> user_view;
            book_item::book_id                    libid{};
            export_format                         format{export_format::original};
            std::string                           search_query;
            size_t                                page{1};
            std::string                           if_none_match;
            std::string                           if_range;
            std::string                           range_header;
            bool                                  head_only{};
            bool                                  keep_alive{true};
        };

        struct completed_response
        {
            uint64_t            conn_id{};
            http_wire_response  wire;
            bool                keep_alive{true};
            bool                is_download{};
        };

        void io_loop();
        void worker_loop();
        void execute_worker_job(const worker_job& job, export_archive_cache& archive_cache, uint64_t& cache_epoch);
        void post_completion(completed_response resp);

        [[nodiscard]] std::shared_ptr<const catalog_snapshot>  current_catalog() const;
        [[nodiscard]] std::shared_ptr<const user_library_view> current_user_view() const;

        socket_runtime_guard m_runtime;

        mutable std::mutex                      m_state_mutex;
        opds_config                             m_config;
        std::shared_ptr<const catalog_snapshot> m_catalog;
        std::shared_ptr<const user_library_view> m_user_view;
        uint64_t                                m_catalog_epoch{};
        std::atomic<uint64_t>                   m_catalog_epoch_atomic{};

        native_socket_t        m_listen_fd{invalid_socket};
        wakeup_channel         m_wakeup;
        std::atomic<bool>      m_running{};
        std::atomic<bool>      m_stopping{};
        std::atomic<uint16_t>  m_bound_port{};

        opds_cache m_cache;
        single_flight<book_cache_key, cached_book_blob, book_cache_key_hash>    m_book_flight;
        single_flight<cover_cache_key, cached_cover_blob, cover_cache_key_hash> m_cover_flight;

        std::mutex              m_jobs_mutex;
        std::condition_variable m_jobs_cv;
        std::deque<worker_job>  m_jobs;

        std::mutex                     m_done_mutex;
        std::deque<completed_response> m_done;

        std::jthread              m_io_thread;
        std::vector<std::jthread> m_workers;
        std::atomic<bool>         m_index_cancel{};
        std::jthread              m_index_thread;

        std::atomic<uint64_t> m_total_requests{};
        std::atomic<uint32_t> m_active_downloads{};
        uint64_t              m_next_conn_id{1};
    };
}
