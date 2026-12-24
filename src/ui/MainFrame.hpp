#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_export.hpp"
#include "books_loader.hpp"
#include "opds/opds_server.hpp"
#include "user_library.hpp"
#include "ui/BookSort.hpp"
#include "ui/DuplicateGroup.hpp"
#include "ui/Genres.hpp"
#include "ui/Theme.hpp"

#include <wx/html/htmlwin.h>
#include <wx/timer.h>

class wxListEvent;

namespace ui
{
    class BookHeroPanel;
    class BookListCtrl;
    class CoverService;
    class ExportService;
    class FacetIndex;
    class FacetSidebar;
    class SearchService;
    class TactileBanner;
    class TactileButton;
    class TactileSplitter;
    class TactileStatusBar;
    class UnifiedToolbar;

    class MainFrame : public wxFrame
    {
    public:
        MainFrame();
        ~MainFrame() override;

        void open_library(const std::filesystem::path& path);
        void open_last_library();

    private:
        enum
        {
            ID_SEARCH_TIMER = wxID_HIGHEST + 10,
            ID_LOAD_TIMER,
            ID_COVER_TIMER,
            ID_BANNER_TIMER,

            ID_OPEN_BOOK = wxID_HIGHEST + 30,
            ID_SAVE_TO_FOLDER,
            ID_OPEN_OUTPUT_FOLDER,
            ID_OPDS_SERVER,
            ID_CLEAR_RECENT,
            ID_FILTER_ACTIVE,
            ID_FILTER_ALL,
            ID_FILTER_DELETED,
            ID_HIDE_DUPLICATES,
            ID_TOGGLE_SIDEBAR,
            ID_SIDEBAR_PANEL,
            ID_SEARCH_BACK,
            ID_SEARCH_FORWARD,
            ID_RESET_COLUMNS,
            ID_SEARCH_HELP,
            ID_TOOLBAR_FILTER,
            ID_SEARCH_BOX,
            ID_HERO_PANEL,
            ID_SAVE_BUTTON,
            ID_OPEN_BUTTON,
            ID_STATUS_BAR,

            ID_MENU_SAVE_AS_FIRST = wxID_HIGHEST + 80,
            ID_CTX_OPEN           = wxID_HIGHEST + 120,
            ID_CTX_SAVE,
            ID_CTX_SAVE_TO_FOLDER,
            ID_CTX_SAVE_SERIES,
            ID_CTX_FIND_AUTHOR,
            ID_CTX_FIND_SERIES,
            ID_CTX_COPY_INFO,
            ID_CTX_COPY_LIBID,
            ID_CTX_SAVE_AS_FIRST = wxID_HIGHEST + 150,
            ID_RECENT_FIRST      = wxID_HIGHEST + 200,
            ID_COL_TOGGLE_FIRST  = wxID_HIGHEST + 240,
            ID_SAVE_CURRENT_SEARCH = wxID_HIGHEST + 260,
            ID_MANAGE_SAVED_SEARCHES,
            ID_CLEAR_RECENT_SEARCHES,
            ID_SAVED_SEARCH_FIRST  = wxID_HIGHEST + 300,
            ID_RECENT_SEARCH_FIRST = wxID_HIGHEST + 450,
            ID_USER_FAV_BTN        = wxID_HIGHEST + 500,
            ID_USER_STATUS_CHOICE,
            ID_USER_SHELVES_BTN,
            ID_USER_RATING_CHOICE,
            ID_USER_NOTE_BTN,
            ID_CTX_TOGGLE_FAV,
            ID_CTX_STATUS_NONE,
            ID_CTX_STATUS_WANT,
            ID_CTX_STATUS_READING,
            ID_CTX_STATUS_READ,
            ID_CTX_NEW_SHELF,
            ID_CTX_SHELF_FIRST = wxID_HIGHEST + 540,
        };

        struct saved_search
        {
            std::string name;
            std::string query;
        };

        struct session_history_entry
        {
            std::string query;
            bool        allow_short{};
        };

        static constexpr size_t max_recent_libraries = 10;
        static constexpr size_t max_search_history   = 50;
        static constexpr size_t max_recent_searches  = 30;

        void build_menus();
        void build_layout();
        void apply_theme();

        void on_open_library(wxCommandEvent& event);
        void on_settings(wxCommandEvent& event);
        void on_save_book(wxCommandEvent& event);
        void on_save_to_folder(wxCommandEvent& event);
        void on_open_book(wxCommandEvent& event);
        void on_open_output_folder(wxCommandEvent& event);
        void on_opds_server(wxCommandEvent& event);
        void on_clear_recent(wxCommandEvent& event);
        void on_filter_selected(book_filter_mode mode);
        void on_toggle_hide_duplicates(wxCommandEvent& event);
        void on_toggle_sidebar(wxCommandEvent& event);
        void on_facets_ready(wxThreadEvent& event);
        void on_facet_activated(wxCommandEvent& event);
        void on_facet_tab_needed(wxCommandEvent& event);
        void on_reset_columns(wxCommandEvent& event);
        void on_search_help(wxCommandEvent& event);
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
        void on_list_col_right_click(wxListEvent& event);
        void on_list_right_click(wxListEvent& event);
        void on_search_history_menu(wxCommandEvent& event);
        void on_cover_timer(wxTimerEvent& event);
        void on_cover_ready(wxThreadEvent& event);
        void on_banner_timer(wxTimerEvent& event);
        void on_details_link_clicked(wxHtmlLinkEvent& event);
        void on_hero_link_clicked(wxCommandEvent& event);
        void on_save_dropdown(wxCommandEvent& event);
        void on_status_format_click(wxCommandEvent& event);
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
        void set_result_summary(const wxString& text);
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
        void sync_filter_ui();
        void update_action_states();
        void fit_action_bar();

        [[nodiscard]] litrealm::books_filter    current_books_filter() const noexcept;
        [[nodiscard]] litrealm::export_format   configured_export_format() const;
        [[nodiscard]] litrealm::export_format   configured_open_format() const;
        [[nodiscard]] litrealm::conflict_policy configured_conflict_policy() const;
        void save_selected_book(std::optional<litrealm::export_format>  format_override     = std::nullopt,
                                std::optional<std::filesystem::path>    output_dir_override = std::nullopt);
        void save_books_batch(std::vector<const litrealm::book_item*> books,
                              std::optional<litrealm::export_format>  format_override     = std::nullopt,
                              std::optional<std::filesystem::path>    output_dir_override = std::nullopt);
        void open_selected_book();
        void run_operator_search(const std::string& query, bool allow_short = false);
        void record_search_history(const std::string& query, bool allow_short);
        void clear_search_history();
        void navigate_search_history(int delta);
        void load_recent_and_saved_searches();
        void record_recent_search(const std::string& query);
        void save_saved_searches();
        void show_manage_saved_searches_dialog();
        void toggle_column_visible(sort_column column);
        void sync_columns_menu();
        void save_column_settings(const std::vector<sort_column>&            visible,
                                  const std::array<int, sort_column_count>& shares);
        void load_user_library_store();
        void persist_user_library_and_refresh();
        void sync_opds_status_badge();
        void refresh_sidebar_facets();
        void apply_sidebar_visibility(bool visible, bool persist);
        void sync_user_bar(const litrealm::book_item* book);
        void toggle_favorite_books(const std::vector<const litrealm::book_item*>& books);
        void set_status_books(const std::vector<const litrealm::book_item*>& books, litrealm::reading_status status);
        void toggle_shelf_books(const std::vector<const litrealm::book_item*>& books, const std::string& shelf);
        void prompt_add_shelf_books(const std::vector<const litrealm::book_item*>& books);
        void edit_note_selected_book();
        void on_user_shelves_click(wxCommandEvent& event);
        void open_output_folder();
        void open_folder_path(const std::filesystem::path& folder);
        void load_recent_libraries();
        void add_recent_library(const std::filesystem::path& path);
        void rebuild_recent_menu();
        [[nodiscard]] std::filesystem::path request_output_dir();

        wxMenu*           m_fileMenu{};
        wxMenu*           m_viewMenu{};
        wxMenu*           m_columns_menu{};
        wxMenu*           m_helpMenu{};
        wxMenu*           m_recent_menu{};
        wxMenu*           m_save_as_menu{};
        UnifiedToolbar*   m_toolbar{};
        TactileBanner*    m_banner{};
        TactileSplitter*  m_outerSplitter{};
        FacetSidebar*     m_sidebar{};
        TactileSplitter*  m_splitter{};
        wxPanel*          m_listPanel{};
        BookListCtrl*     m_list{};
        wxPanel*          m_detailsPanel{};
        BookHeroPanel*    m_hero{};
        wxPanel*          m_heroDivider{};
        wxPanel*          m_userBar{};
        TactileButton*    m_favBtn{};
        wxChoice*         m_statusChoice{};
        TactileButton*    m_shelvesBtn{};
        wxChoice*         m_userRatingChoice{};
        TactileButton*    m_noteBtn{};
        bool              m_updating_user_bar{};
        wxHtmlWindow*     m_details{};
        wxPanel*          m_actionBar{};
        TactileButton*    m_openBookBtn{};
        TactileButton*    m_saveBtn{};
        TactileStatusBar* m_statusBar{};

        wxString m_details_html;
        wxString m_details_annotation;
        wxString m_result_summary;
        wxString m_status_message;

        std::shared_ptr<litrealm::book_collection>          m_library;
        litrealm::user_library_store                        m_user_store;
        std::string                                         m_collection_key;
        std::shared_ptr<const litrealm::user_library_view>  m_user_view;
        uint64_t                                            m_user_view_epoch{1};
        std::shared_ptr<const genre_label_map>              m_genre_labels;
        std::shared_ptr<const edition_group_map>            m_edition_groups;
        size_t                                              m_hidden_duplicates{};
        std::vector<const litrealm::book_item*>             m_catalog;
        std::string                                m_current_query;
        bool                                       m_current_query_allow_short{};
        std::vector<session_history_entry>         m_search_history;
        size_t                                     m_search_history_index{};
        bool                                       m_navigating_history{};
        std::vector<std::string>                   m_recent_searches;
        std::vector<saved_search>                  m_saved_searches;
        std::vector<std::filesystem::path>         m_recent_libraries;

        std::unique_ptr<SearchService> m_search_service;
        std::unique_ptr<CoverService>  m_cover_service;
        std::unique_ptr<ExportService>               m_export_service;
        std::unique_ptr<FacetIndex>                  m_facet_index;
        std::unique_ptr<litrealm::opds::opds_server> m_opds_server;
        uint64_t                                     m_library_epoch{};
        bool                           m_sidebar_visible{};
        int                            m_sidebar_width{230};
        litrealm::load_progress        m_load_progress;

        // A library requested while a load runs; an engaged empty path means "clear the library".
        std::optional<std::filesystem::path> m_pending_library_path;

        wxTimer m_search_timer;
        wxTimer m_load_timer;
        wxTimer m_cover_timer;
        wxTimer m_banner_timer;

        const litrealm::book_item* m_selected_book{};
        const litrealm::book_item* m_selected_canonical_book{};
        const litrealm::book_item* m_inspected_edition_override{};
        bool                       m_loading{};
        bool                       m_hide_duplicates{};
        book_filter_mode           m_filter{book_filter_mode::active};
        theme_mode                 m_theme_mode{theme_mode::system};
        theme_palette              m_palette{make_theme_palette(false)};
        double_click_action        m_double_click{double_click_action::save};
        sort_spec                  m_sort_spec{};

        std::atomic<bool> m_cache_write_cancel{};
        std::jthread      m_cache_write_thread;
        std::jthread      m_load_thread;
    };
}
