#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_export.hpp"

#include <condition_variable>
#include <deque>
#include <mutex>

wxDECLARE_EVENT(EVT_EXPORT_PROGRESS, wxThreadEvent);
wxDECLARE_EVENT(EVT_EXPORT_DONE, wxThreadEvent);

namespace ui
{
    struct export_progress
    {
        size_t done{};
        size_t total{};
    };

    struct export_result
    {
        bool                               open_in_reader{};
        size_t                             succeeded{};
        size_t                             skipped{};
        size_t                             failed{};
        std::filesystem::path              output_dir;
        std::filesystem::path              last_path;
        std::vector<std::filesystem::path> saved_files;
        std::vector<std::filesystem::path> skipped_files;
        std::string                        first_error;
    };

    class ExportService
    {
    public:
        explicit ExportService(wxEvtHandler* sink);
        ~ExportService();

        ExportService(const ExportService&)            = delete;
        ExportService& operator=(const ExportService&) = delete;

        void export_books(std::shared_ptr<const litrealm::book_collection> collection,
                          std::vector<const litrealm::book_item*>          books,
                          std::filesystem::path                            output_dir,
                          std::string                                      filename_template,
                          litrealm::export_format                          format = litrealm::export_format::original);

        void open_book(std::shared_ptr<const litrealm::book_collection> collection,
                       const litrealm::book_item&                       book,
                       std::filesystem::path                            open_dir);

        void stop();

        // Prunes oldest files in `dir` so count <= max_files and total size <= max_bytes.
        static void prune_open_dir(const std::filesystem::path& dir,
                                   size_t                       max_files = 50,
                                   uint64_t                     max_bytes = 100ull * 1024 * 1024);

    private:
        struct export_job
        {
            std::shared_ptr<const litrealm::book_collection> collection;
            std::vector<const litrealm::book_item*>          books;
            std::filesystem::path                            output_dir;
            std::string                                      filename_template;
            litrealm::export_format                          format{litrealm::export_format::original};
            bool                                             open_in_reader{};
        };

        void run();

        wxEvtHandler*               m_sink;
        mutable std::mutex          m_mutex;
        std::condition_variable_any m_condition;
        std::deque<export_job>      m_queue;
        std::atomic<bool>           m_stop{};
        std::jthread                m_thread;
    };
}
