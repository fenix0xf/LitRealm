#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "ui/CoverCanvas.hpp"
#include "ui/Icons.hpp"
#include "ui/Theme.hpp"

#include <wx/splitter.h>

#include <array>
#include <optional>
#include <string>
#include <vector>

wxDECLARE_EVENT(EVT_TACTILE_CLICK, wxCommandEvent);
wxDECLARE_EVENT(EVT_TACTILE_DROPDOWN, wxCommandEvent);
wxDECLARE_EVENT(EVT_SEGMENTED_CHANGE, wxCommandEvent);
wxDECLARE_EVENT(EVT_SEARCH_HELP, wxCommandEvent);
wxDECLARE_EVENT(EVT_SEARCH_HISTORY_MENU, wxCommandEvent);
wxDECLARE_EVENT(EVT_STATUS_FORMAT_CLICK, wxCommandEvent);
wxDECLARE_EVENT(EVT_STATUS_OPDS_CLICK, wxCommandEvent);
wxDECLARE_EVENT(EVT_BANNER_OPEN_FOLDER, wxCommandEvent);
wxDECLARE_EVENT(EVT_BANNER_CANCEL, wxCommandEvent);
wxDECLARE_EVENT(EVT_HERO_LINK_CLICK, wxCommandEvent);

namespace ui
{
    // Variant A beveled tactile button (supports optional SVG icon, compact icon-only mode,
    // primary Aqua blue style, and optional split dropdown segment).
    class TactileButton : public wxControl
    {
    public:
        TactileButton(wxWindow*             parent,
                      wxWindowID            id,
                      const wxString&       label          = wxEmptyString,
                      std::optional<icon_id> icon          = std::nullopt,
                      bool                  primary        = false,
                      bool                  split_dropdown = false,
                      bool                  toolbar_style  = false);

        void apply_theme(const theme_palette& palette);
        void set_button_label(const wxString& label);
        void set_compact(bool compact);
        bool Enable(bool enable = true) override;

        [[nodiscard]] wxRect dropdown_screen_rect() const;

    private:
        enum class hit_zone { none, main, dropdown };

        wxSize   DoGetBestClientSize() const override;
        hit_zone hit_test(const wxPoint& pt) const;
        int      dropdown_width() const;
        void     fire_zone(hit_zone zone);
        void     rebuild_icons();

        void on_paint(wxPaintEvent& event);
        void on_motion(wxMouseEvent& event);
        void on_leave(wxMouseEvent& event);
        void on_left_down(wxMouseEvent& event);
        void on_left_up(wxMouseEvent& event);
        void on_capture_lost(wxMouseCaptureLostEvent& event);
        void on_key_down(wxKeyEvent& event);
        void on_focus(wxFocusEvent& event);

        theme_palette          m_palette{make_theme_palette(false)};
        wxString               m_label;
        std::optional<icon_id> m_icon;
        bool                   m_primary{};
        bool                   m_split{};
        bool                   m_compact{};
        hit_zone               m_hover{hit_zone::none};
        hit_zone               m_pressed{hit_zone::none};
        wxBitmapBundle         m_icon_enabled;
        wxBitmapBundle         m_icon_disabled;
        wxBitmapBundle         m_dropdown_enabled;
        wxBitmapBundle         m_dropdown_disabled;
    };

    // Classic OS X 3-segment beveled capsule (Active | All | Deleted).
    class SegmentedFilter : public wxControl
    {
    public:
        explicit SegmentedFilter(wxWindow* parent, wxWindowID id = wxID_ANY);

        void                       apply_theme(const theme_palette& palette);
        void                       set_mode(book_filter_mode mode);

    private:
        wxSize DoGetBestClientSize() const override;
        int    segment_at(const wxPoint& pt) const;
        void   select_index(int index, bool emit_event);

        void on_paint(wxPaintEvent& event);
        void on_motion(wxMouseEvent& event);
        void on_leave(wxMouseEvent& event);
        void on_left_down(wxMouseEvent& event);
        void on_left_up(wxMouseEvent& event);
        void on_capture_lost(wxMouseCaptureLostEvent& event);
        void on_key_down(wxKeyEvent& event);
        void on_focus(wxFocusEvent& event);

        theme_palette           m_palette{make_theme_palette(false)};
        std::array<wxString, 3> m_labels;
        book_filter_mode        m_mode{book_filter_mode::active};
        int                     m_hover{-1};
        int                     m_pressed{-1};
    };

    // Variant A recessed capsule search field wrapping wxTextCtrl(wxBORDER_NONE).
    // Uses a widget-scoped GtkCssProvider on GTK3 so text selection & placeholder keep high contrast.
    class RecessedSearchBox : public wxPanel
    {
    public:
        RecessedSearchBox(wxWindow* parent, wxWindowID id = wxID_ANY);
        ~RecessedSearchBox() override;

        void                 apply_theme(const theme_palette& palette);
        [[nodiscard]] wxString GetValue() const;
        void                 ChangeValue(const wxString& value);
        [[nodiscard]] bool   IsEmpty() const;
        void                 SelectAll();
        void                 SetFocus() override;
        bool                 Enable(bool enable = true) override;
        [[nodiscard]] wxRect history_anchor_screen_rect() const;

    private:
        enum class button_zone { none, history, clear, help };

        wxSize      DoGetBestClientSize() const override;
        wxRect      history_rect() const;
        wxRect      clear_rect() const;
        wxRect      help_rect() const;
        button_zone hit_test(const wxPoint& pt) const;
        void        layout_inner();
        void        apply_gtk_css();
        void        rebuild_icons();
        void        sync_hover_after_text_change();

        void on_paint(wxPaintEvent& event);
        void on_size(wxSizeEvent& event);
        void on_motion(wxMouseEvent& event);
        void on_leave(wxMouseEvent& event);
        void on_left_down(wxMouseEvent& event);
        void on_left_up(wxMouseEvent& event);
        void on_capture_lost(wxMouseCaptureLostEvent& event);

        theme_palette  m_palette{make_theme_palette(false)};
        wxTextCtrl*    m_text{};
        bool           m_has_text{};
        bool           m_focused{};
        button_zone    m_hover{button_zone::none};
        button_zone    m_pressed{button_zone::none};
        wxBitmapBundle m_search_icon;
        wxBitmapBundle m_search_disabled_icon;
        wxBitmapBundle m_dropdown_icon;
        wxBitmapBundle m_dropdown_hover_icon;
        wxBitmapBundle m_clear_icon;
        wxBitmapBundle m_clear_hover_icon;
        wxBitmapBundle m_help_icon;
        wxBitmapBundle m_help_hover_icon;
#ifdef __WXGTK3__
        void*         m_gtk_css_provider{};
#endif
    };

    // Unified Variant A brushed metallic / graphite toolbar combining actions, filter, history, and search.
    class UnifiedToolbar : public wxPanel
    {
    public:
        UnifiedToolbar(wxWindow* parent,
                       wxWindowID sidebar_id,
                       wxWindowID open_id,
                       wxWindowID save_id,
                       wxWindowID open_folder_id,
                       wxWindowID settings_id,
                       wxWindowID filter_id,
                       wxWindowID back_id,
                       wxWindowID forward_id,
                       wxWindowID search_id);

        void apply_theme(const theme_palette& palette);
        void set_open_enabled(bool enabled);
        void set_save_enabled(bool enabled);
        void set_history_enabled(bool can_back, bool can_forward);

        [[nodiscard]] SegmentedFilter*   filter() const noexcept { return m_filter; }
        [[nodiscard]] RecessedSearchBox* search_box() const noexcept { return m_search; }

    private:
        void on_paint(wxPaintEvent& event);
        void on_size(wxSizeEvent& event);
        void update_compact_mode();

        theme_palette      m_palette{make_theme_palette(false)};
        TactileButton*     m_sidebarBtn{};
        TactileButton*     m_openBtn{};
        TactileButton*     m_saveBtn{};
        TactileButton*     m_folderBtn{};
        TactileButton*     m_settingsBtn{};
        SegmentedFilter*   m_filter{};
        TactileButton*     m_backBtn{};
        TactileButton*     m_forwardBtn{};
        RecessedSearchBox* m_search{};
        bool               m_compact{};
    };

    // Non-blocking themed notification strip with permanent "Open folder" and "×" buttons.
    class TactileBanner : public wxPanel
    {
    public:
        explicit TactileBanner(wxWindow* parent);

        void apply_theme(const theme_palette& palette);
        void show_message(const wxString& message, const std::filesystem::path& folder);
        void show_progress(const wxString& message);
        void dismiss();

        [[nodiscard]] const std::filesystem::path& folder() const noexcept { return m_folder; }

    private:
        void on_paint(wxPaintEvent& event);

        theme_palette         m_palette{make_theme_palette(false)};
        wxString              m_message;
        std::filesystem::path m_folder;
        TactileButton*        m_openFolderBtn{};
        TactileButton*        m_cancelBtn{};
        TactileButton*        m_closeBtn{};
    };

    // Splitter with a crisp 1px themed hairline sash instead of 3D bevels.
    class TactileSplitter : public wxSplitterWindow
    {
    public:
        explicit TactileSplitter(wxWindow* parent, wxWindowID id = wxID_ANY);

        void apply_theme(const theme_palette& palette);
        void DrawSash(wxDC& dc) override;

    private:
        theme_palette m_palette{make_theme_palette(false)};
    };

    // Finder-style bottom status bar drawing left status, clickable format badge, and right collection name.
    class TactileStatusBar : public wxPanel
    {
    public:
        explicit TactileStatusBar(wxWindow* parent, wxWindowID id = wxID_ANY);

        void apply_theme(const theme_palette& palette);
        void set_left_text(const wxString& text);
        void set_right_text(const wxString& text);
        void set_format_label(const wxString& short_label);
        void set_opds_label(const wxString& label);
        [[nodiscard]] wxRect format_badge_screen_rect() const;

    private:
        wxSize DoGetBestClientSize() const override;
        int    max_right_text_width(const wxSize& sz) const;
        wxRect compute_format_badge_rect(const wxSize& sz, wxReadOnlyDC& dc) const;
        wxRect compute_opds_badge_rect(const wxSize& sz, wxReadOnlyDC& dc, const wxRect& fmt_rect) const;

        void on_paint(wxPaintEvent& event);
        void on_motion(wxMouseEvent& event);
        void on_leave(wxMouseEvent& event);
        void on_left_down(wxMouseEvent& event);
        void on_left_up(wxMouseEvent& event);
        void on_capture_lost(wxMouseCaptureLostEvent& event);

        theme_palette m_palette{make_theme_palette(false)};
        wxString      m_left_text;
        wxString      m_right_text;
        wxString      m_format_text;
        wxString      m_opds_text;
        wxRect        m_badge_rect;
        wxRect        m_opds_rect;
        bool          m_badge_hover{};
        bool          m_badge_pressed{};
        bool          m_opds_hover{};
        bool          m_opds_pressed{};
    };

    // Right-pane Book Hero header: optional CoverCanvas on the left + custom-painted metadata on the right
    // (capped 3-line bold serif title, 2 clickable authors + "+N", 1-line series link, meta+gold stars,
    // deleted badge, and up to 4 tactile clickable genre chips). Zero per-book child widget churn.
    class BookHeroPanel : public wxPanel
    {
    public:
        struct display_state
        {
            bool authors_truncated{};
            bool genres_truncated{};
        };

        explicit BookHeroPanel(wxWindow* parent);

        void          apply_theme(const theme_palette& palette);
        display_state set_book(const litrealm::book_item& book);
        bool          set_cover(litrealm::book_item::book_id book_id, std::span<const std::byte> bytes);
        void          clear_cover();
        void          clear_cover_cache();
        void          clear();

    private:
        class MetaView;

        void update_cover_visibility(bool visible);

        CoverCanvas*  m_cover{};
        MetaView*     m_meta{};
    };
}
