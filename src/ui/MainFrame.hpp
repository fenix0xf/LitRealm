#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_loader.hpp"
#include "gen/LitRealmFrames.h"

#include <wx/timer.h>

class wxListEvent;
class wxStaticBitmap;

namespace ui
{
    class BookListCtrl;
    class CoverService;
    class SearchService;

    class MainFrame : public gen::MainFrameBase
    {
    public:
        MainFrame();
        ~MainFrame() override;

        void open_library(const std::filesystem::path& path);
        void open_last_library();

    private:
        enum class filter_mode
        {
            active,
            all,
            deleted,
        };

        enum
        {
            ID_SEARCH_TIMER = 100,
            ID_LOAD_TIMER   = 101,
            ID_COVER_TIMER  = 102,
        };

        void on_open_library(wxCommandEvent& event);
        void on_settings(wxCommandEvent& event);
        void on_save_book(wxCommandEvent& event);
        void on_show_deleted(wxCommandEvent& event);
        void on_filter_active(wxCommandEvent& event);
        void on_filter_all(wxCommandEvent& event);
        void on_filter_deleted(wxCommandEvent& event);
        void on_about(wxCommandEvent& event);
        void on_exit(wxCommandEvent& event);

        void on_search_text(wxCommandEvent& event);
        void on_search_enter(wxCommandEvent& event);
        void on_search_cancel(wxCommandEvent& event);
        void on_search_timer(wxTimerEvent& event);
        void on_search_results(wxThreadEvent& event);

        void on_list_selected(wxListEvent& event);
        void on_list_activated(wxListEvent& event);
        void on_cover_timer(wxTimerEvent& event);
        void on_cover_ready(wxThreadEvent& event);

        void on_load_timer(wxTimerEvent& event);
        void on_library_loaded(wxThreadEvent& event);
        void on_system_colour_changed(wxSysColourChangedEvent& event);

        void load_library(const std::filesystem::path& path);
        void request_library(const std::filesystem::path& path);
        void apply_pending_library();
        void clear_library();
        void start_search();
        void apply_filter();
        void set_book_list(std::vector<const litrealm::book_item*> books);
        void set_result_label(const wxString& text);
        void remember_book(const litrealm::book_item& book);
        void set_placeholder();
        void update_library_status();
        void show_short_query_hint();
        void save_view_settings();
        void update_details(const litrealm::book_item& book);
        void clear_details();
        void set_details_html(wxString html);
        void render_details_html();
        void request_cover();
        void save_selected_book();
        void set_save_enabled(bool enabled);
        [[nodiscard]] std::filesystem::path request_output_dir();

        [[nodiscard]] filter_mode effective_filter() const;
        void                     set_show_deleted_ui();

        BookListCtrl*   m_list{};
        wxStaticBitmap* m_cover{};
        wxString        m_details_html;

        std::shared_ptr<litrealm::book_collection> m_library;
        std::vector<const litrealm::book_item*>    m_catalog;
        std::string                                m_current_query;

        std::unique_ptr<SearchService> m_search_service;
        std::unique_ptr<CoverService>  m_cover_service;
        std::jthread                   m_load_thread;
        litrealm::load_progress        m_load_progress;

        // A library requested while a load runs; an engaged empty path means "clear the library".
        std::optional<std::filesystem::path> m_pending_library_path;

        wxTimer m_search_timer;
        wxTimer m_load_timer;
        wxTimer m_cover_timer;

        const litrealm::book_item* m_selected_book{};
        bool                       m_show_deleted{};
        bool                       m_loading{};
        filter_mode                m_filter{filter_mode::active};
    };
}
