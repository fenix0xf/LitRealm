#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_export.hpp"
#include "books_loader.hpp"
#include "gen/LitRealmFrames.h"
#include "ui/BookSort.hpp"

#include <wx/timer.h>

class wxListEvent;
class wxStaticBitmap;

namespace ui
{
    class BookListCtrl;
    class CoverService;
    class ExportService;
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
            ID_CTX_OPEN     = wxID_HIGHEST + 100,
            ID_CTX_SAVE,
            ID_CTX_SAVE_SERIES,
            ID_CTX_FIND_AUTHOR,
            ID_CTX_FIND_SERIES,
            ID_CTX_COPY_INFO,
            ID_CTX_COPY_LIBID,
            ID_CTX_SAVE_AS_FIRST = wxID_HIGHEST + 150,
            ID_RECENT_FIRST      = wxID_HIGHEST + 200,
        };

        static constexpr size_t max_recent_libraries = 10;
        static constexpr size_t max_search_history   = 50;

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
        void on_list_deselected(wxListEvent& event);
        void on_list_activated(wxListEvent& event);
        void on_list_col_click(wxListEvent& event);
        void on_list_right_click(wxListEvent& event);
        void on_cover_timer(wxTimerEvent& event);
        void on_cover_ready(wxThreadEvent& event);
        void on_details_link_clicked(wxHtmlLinkEvent& event);
        void on_export_progress(wxThreadEvent& event);
        void on_export_done(wxThreadEvent& event);
        void on_char_hook(wxKeyEvent& event);
        void on_recent_library(wxCommandEvent& event);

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
        void set_status_message(const wxString& text);
        void set_right_status(const wxString& text);
        void update_status_left();
        void update_library_status();
        void show_short_query_hint();
        void save_view_settings();
        void update_details(const litrealm::book_item& book);
        void clear_details();
        void set_details_html(wxString html);
        void render_details_html();
        void request_cover();
        litrealm::export_format configured_export_format() const;
        void save_selected_book(std::optional<litrealm::export_format> format_override = std::nullopt);
        void save_books_batch(std::vector<const litrealm::book_item*> books,
                              std::optional<litrealm::export_format>  format_override = std::nullopt);
        void open_selected_book();
        void update_save_button();
        void set_save_enabled(bool enabled);
        void run_operator_search(const std::string& query);
        void record_search_history(const std::string& query);
        void navigate_search_history(int delta);
        void open_output_folder();
        void load_recent_libraries();
        void add_recent_library(const std::filesystem::path& path);
        void rebuild_recent_menu();
        [[nodiscard]] std::filesystem::path request_output_dir();

        [[nodiscard]] filter_mode effective_filter() const;
        void                     set_show_deleted_ui();

        BookListCtrl*   m_list{};
        wxStaticBitmap* m_cover{};
        wxMenu*         m_recent_menu{};
        wxString        m_details_html;
        wxString        m_details_annotation;
        wxString        m_status_message;

        std::shared_ptr<litrealm::book_collection> m_library;
        std::vector<const litrealm::book_item*>    m_catalog;
        std::string                                m_current_query;
        std::vector<std::string>                   m_search_history;
        size_t                                     m_search_history_index{};
        bool                                       m_navigating_history{};
        std::vector<std::filesystem::path>         m_recent_libraries;

        std::unique_ptr<SearchService> m_search_service;
        std::unique_ptr<CoverService>  m_cover_service;
        std::unique_ptr<ExportService> m_export_service;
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
        sort_spec                  m_sort_spec{};
        sort_spec                  m_catalog_sort_spec{};

        std::atomic<bool> m_cache_write_cancel{};
        std::jthread      m_cache_write_thread;
        std::jthread      m_load_thread;
    };
}
