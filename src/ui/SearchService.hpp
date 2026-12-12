#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "ui/BookSort.hpp"

#include <condition_variable>
#include <mutex>

wxDECLARE_EVENT(EVT_SEARCH_RESULTS, wxThreadEvent);

namespace ui
{
    struct search_result
    {
        uint64_t                                generation{};
        std::string                             query;
        std::vector<const litrealm::book_item*> books;
        double                                  elapsed_ms{};
        std::string                             error;
        bool                                    catalog_sort{};
        sort_spec                               sort{};
    };

    class SearchService
    {
    public:
        explicit SearchService(wxEvtHandler* sink);
        ~SearchService();

        SearchService(const SearchService&)            = delete;
        SearchService& operator=(const SearchService&) = delete;

        void cancel();
        void search(std::shared_ptr<const litrealm::book_collection> collection,
                    std::string                                      query,
                    litrealm::search_options                         options,
                    sort_spec                                        sort = {});
        void sort_catalog(std::shared_ptr<const litrealm::book_collection> collection, sort_spec sort);
        void stop();

        // Generation of the latest request; results carry the generation they were computed for.
        [[nodiscard]] uint64_t generation() const noexcept;

    private:
        struct request
        {
            std::shared_ptr<const litrealm::book_collection> collection;
            std::string                                      query;
            litrealm::search_options                         options;
            sort_spec                                        sort;
            uint64_t                                         generation{};
            bool                                             catalog_sort{};
        };

        void run();

        wxEvtHandler*                                          m_sink;
        mutable std::mutex                                     m_mutex;
        std::condition_variable_any                            m_condition;
        std::optional<request>                                 m_pending;
        std::atomic<uint64_t>                                  m_generation{};
        std::atomic<bool>                                      m_cancel{};
        bool                                                   m_stop{};
        std::jthread                                           m_thread;
    };
}
