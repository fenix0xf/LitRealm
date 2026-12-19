#include "pch.hpp"

#include "ui/MainFrame.hpp"

#include "version.h"

#include "ui/BookListCtrl.hpp"
#include "ui/BookSort.hpp"
#include "ui/CoverService.hpp"
#include "ui/ExportService.hpp"
#include "ui/Format.hpp"
#include "ui/I18n.hpp"
#include "ui/Icons.hpp"
#include "ui/SearchService.hpp"
#include "ui/SettingsDialog.hpp"
#include "ui/TactileControls.hpp"

#include "books_export.hpp"

#include "inpx/index_cache.hpp"
#include "inpx/inpx_loader.hpp"

#include <wx/clipbrd.h>
#include <wx/config.h>
#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/iconbndl.h>
#ifdef __WXGTK__
#include <wx/generic/msgdlgg.h>
#else
#include <wx/msgdlg.h>
#endif
#include <wx/settings.h>
#include <wx/srchctrl.h>
#include <wx/statbmp.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

wxDEFINE_EVENT(EVT_LIBRARY_LOADED, wxThreadEvent);

namespace
{
    struct load_result
    {
        std::filesystem::path                      path;
        std::filesystem::path                      cache_path;
        std::shared_ptr<litrealm::book_collection> collection;
        std::vector<const litrealm::book_item*>    catalog;
        std::string                                error;
        ui::sort_spec                              sort{};
        bool                                       from_cache{};
    };

    bool same_library(const wxString& saved_path, const std::filesystem::path& path)
    {
        if (saved_path == ui::to_wx_string(path))
        {
            return true;
        }

        std::error_code ec;
        return std::filesystem::equivalent(ui::to_fs_path(saved_path), path, ec);
    }

    wxString url_encode_utf8(const std::string_view text)
    {
        static constexpr char hex[] = "0123456789ABCDEF";
        std::string           out;
        out.reserve(text.size() * 2);

        for (unsigned char c : text)
        {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                || c == '-' || c == '_' || c == '.' || c == '~')
            {
                out.push_back(static_cast<char>(c));
            }
            else
            {
                out.push_back('%');
                out.push_back(hex[c >> 4]);
                out.push_back(hex[c & 0x0Fu]);
            }
        }

        return wxString::FromAscii(out.data(), out.size());
    }

    std::string url_decode_utf8(const std::string_view text)
    {
        auto hex_val = [](const char c) -> int
        {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };

        std::string out;
        out.reserve(text.size());

        for (size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == '%' && i + 2 < text.size())
            {
                const int hi = hex_val(text[i + 1]);
                const int lo = hex_val(text[i + 2]);

                if (hi >= 0 && lo >= 0)
                {
                    out.push_back(static_cast<char>((hi << 4) | lo));
                    i += 2;
                    continue;
                }
            }

            out.push_back(text[i]);
        }

        return out;
    }

    std::filesystem::path user_cache_root()
    {
#ifdef _WIN32
        return ui::to_fs_path(wxStandardPaths::Get().GetUserLocalDataDir());
#else
        if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg != '\0')
        {
            return std::filesystem::path{xdg} / "LitRealm";
        }

        if (const char* home = std::getenv("HOME"); home && *home != '\0')
        {
            return std::filesystem::path{home} / ".cache" / "LitRealm";
        }

        return std::filesystem::temp_directory_path() / "LitRealm";
#endif
    }

    constexpr size_t batch_export_confirm_threshold = 50;

    bool is_descendant_or_self(const wxWindow* focus, const wxWindow* ancestor)
    {
        for (const wxWindow* w = focus; w != nullptr; w = w->GetParent())
        {
            if (w == ancestor)
            {
                return true;
            }
        }

        return false;
    }

    wxString escape_menu_label(wxString text)
    {
        text.Replace("&", "&&");
        return text;
    }

    void show_message_with_icon(wxWindow* parent, const wxString& message, const wxString& caption, const long style)
    {
#ifdef __WXGTK__
        // GTK 3.12+ GtkMessageDialog hides icons per GNOME HIG; wxGenericMessageDialog renders
        // the standard theme icon.
        wxGenericMessageDialog dialog{parent, message, caption, style};
        dialog.ShowModal();
#else
        wxMessageBox(message, caption, style, parent);
#endif
    }

    // Shows a summary dialog with "Open folder" (Yes) and "Close" (No) buttons; returns true if user clicked Open folder.
    bool show_export_summary_dialog(wxWindow* parent, const wxString& message, const wxString& caption, const long icon_flag)
    {
#ifdef __WXGTK__
        wxGenericMessageDialog dialog{parent, message, caption, wxYES_NO | wxNO_DEFAULT | icon_flag};
#else
        wxMessageDialog dialog{parent, message, caption, wxYES_NO | wxNO_DEFAULT | icon_flag};
#endif
        dialog.SetYesNoLabels(_("Open folder"), _("Close"));
        return dialog.ShowModal() == wxID_YES;
    }

    void show_search_syntax_dialog(wxWindow* parent, const ui::theme_palette& palette)
    {
        wxDialog dlg{parent,
                     wxID_ANY,
                     _("Search syntax and shortcuts"),
                     wxDefaultPosition,
                     parent->FromDIP(wxSize(560, 480)),
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER};

        auto* sizer = new wxBoxSizer(wxVERTICAL);
        auto* html  = new wxHtmlWindow(&dlg, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxHW_SCROLLBAR_AUTO | wxBORDER_NONE);
        html->SetBorders(14);

        const wxString bg   = palette.inspector_bg.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString fg   = palette.inspector_text.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString mut  = palette.inspector_muted.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString link = palette.inspector_link.GetAsString(wxC2S_HTML_SYNTAX);

        wxString body;
        body += "<html><body bgcolor=\"" + bg + "\" text=\"" + fg + "\" link=\"" + link + "\">";
        body += "<h3>" + ui::html_escape(_("Search operators")) + "</h3>";
        body += "<p><font color=\"" + mut + "\">"
                + ui::html_escape(_("Each plain word must contain at least 3 characters. Prefix any clause with '-' to exclude matches, and wrap multi-word values in quotes."))
                + "</font></p>";
        body += "<table cellpadding=\"4\" cellspacing=\"0\" width=\"100%\">";
        auto add_op = [&](const wxString& syntax, const wxString& desc)
        {
            body += "<tr><td nowrap><code><b>" + ui::html_escape(syntax) + "</b></code></td><td>" + ui::html_escape(desc) + "</td></tr>";
        };
        add_op("author:\"Name\"", _("Match author name (short initials allowed with full name)"));
        add_op("title:\"Words\"", _("Match book title"));
        add_op("series:\"Name\"", _("Match series name"));
        add_op("genre:sf_fantasy", _("Filter by genre code"));
        add_op("lang:ru", _("Filter by language code"));
        add_op("ext:fb2", _("Filter by file extension"));
        add_op("year:2015..2025", _("Publication year or range (2020.., ..2010, 2018)"));
        add_op("rate:4..5", _("Rating value or range (0..5)"));
        add_op("-genre:love", _("Exclude matching books"));
        body += "</table>";

        body += "<h3>" + ui::html_escape(_("Keyboard shortcuts")) + "</h3>";
        body += "<table cellpadding=\"4\" cellspacing=\"0\" width=\"100%\">";
        add_op("Ctrl+F, /", _("Focus search field"));
        add_op("Esc", _("Clear search or return focus to book list"));
        add_op("Down", _("Move from search field to book list"));
        add_op("Alt+Left / Alt+Right", _("Navigate search history"));
        add_op("Ctrl+O", _("Open INPX library"));
        add_op("Ctrl+S", _("Save selected book(s)"));
        add_op("Ctrl+Enter", _("Open selected book in system reader"));
        add_op("Ctrl+Shift+O", _("Open configured output folder"));
        add_op("Ctrl+,", _("Open Settings"));
        add_op("F1", _("Show this help"));
        body += "</table></body></html>";

        html->SetPage(body);
        sizer->Add(html, 1, wxEXPAND);

        auto* btn_row = new wxBoxSizer(wxHORIZONTAL);
        auto* close   = new wxButton(&dlg, wxID_OK, _("Close"));
        close->SetDefault();
        btn_row->AddStretchSpacer(1);
        btn_row->Add(close, 0, wxALL, dlg.FromDIP(10));
        sizer->Add(btn_row, 0, wxEXPAND);

        dlg.SetSizer(sizer);
        dlg.SetEscapeId(wxID_OK);
        dlg.CentreOnParent();
        dlg.ShowModal();
    }

    void show_about_dialog(wxWindow* parent)
    {
        wxDialog dlg{parent,
                     wxID_ANY,
                     _("About LitRealm"),
                     wxDefaultPosition,
                     wxDefaultSize,
                     wxDEFAULT_DIALOG_STYLE};

        auto* root = new wxBoxSizer(wxVERTICAL);
        auto* top  = new wxBoxSizer(wxHORIZONTAL);

        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        const auto       icon_path = ui::to_fs_path(executable.GetPath()) / "assets" / "LitRealm_128x128.png";
        {
            wxLogNull no_log;
            wxImage   img;
            if (img.LoadFile(ui::to_wx_string(icon_path), wxBITMAP_TYPE_PNG) && img.IsOk())
            {
                const int    sz   = dlg.FromDIP(64);
                const wxSize phys = dlg.ToPhys(wxSize(sz, sz));
                wxBitmap     bmp(img.Scale(std::max(1, phys.x), std::max(1, phys.y), wxIMAGE_QUALITY_HIGH),
                                 wxBITMAP_SCREEN_DEPTH,
                                 dlg.GetContentScaleFactor());
                auto*        sb = new wxStaticBitmap(&dlg, wxID_ANY, bmp);
                sb->SetMinSize(wxSize(sz, sz));
                top->Add(sb, 0, wxALIGN_TOP | wxRIGHT, dlg.FromDIP(14));
            }
        }

        auto* info = new wxBoxSizer(wxVERTICAL);
        auto* name = new wxStaticText(&dlg, wxID_ANY, wxString::FromUTF8("LitRealm " LITREALM_VERSION));
        wxFont nf  = name->GetFont();
        nf.SetPointSize(nf.GetPointSize() + 5);
        nf.MakeBold();
        name->SetFont(nf);
        info->Add(name, 0, wxBOTTOM, dlg.FromDIP(4));

        auto* desc = new wxStaticText(&dlg, wxID_ANY,
                                      _("A fast desktop browser and converter for local INPX book libraries."));
        desc->Wrap(dlg.FromDIP(340));
        info->Add(desc, 0, wxBOTTOM, dlg.FromDIP(8));

        auto* formats = new wxStaticText(&dlg, wxID_ANY,
                                         _("Native export formats: Original, FB2.ZIP, EPUB 2, EPUB 3, KEPUB, KEPUB 3, TXT, Markdown."));
        wxFont sf = formats->GetFont();
        sf.MakeSmaller();
        formats->SetFont(sf);
        formats->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
        formats->Wrap(dlg.FromDIP(340));
        info->Add(formats, 0, wxBOTTOM, dlg.FromDIP(10));

        auto* meta     = new wxFlexGridSizer(2, dlg.FromDIP(3), dlg.FromDIP(10));
        auto  add_meta = [&](const wxString& label, const wxString& value)
        {
            auto* k = new wxStaticText(&dlg, wxID_ANY, label);
            k->SetFont(sf);
            k->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
            auto* v = new wxStaticText(&dlg, wxID_ANY, value);
            v->SetFont(sf);
            meta->Add(k, 0, wxALIGN_CENTER_VERTICAL);
            meta->Add(v, 0, wxALIGN_CENTER_VERTICAL);
        };
        add_meta(_("Version:"), wxString::FromUTF8(LITREALM_VERSION));
        add_meta(_("Commit:"), wxString::FromUTF8(LITREALM_GIT_REVISION));
        add_meta(_("Built:"), wxString::FromUTF8(LITREALM_BUILD_TIMESTAMP));
        add_meta(_("Author:"), wxString::FromUTF8(LITREALM_AUTHOR));
        add_meta(_("License:"), wxString::FromUTF8(LITREALM_LICENSE));
        info->Add(meta, 0, wxEXPAND);

        top->Add(info, 1, wxEXPAND);
        root->Add(top, 1, wxEXPAND | wxALL, dlg.FromDIP(16));

        auto* btn_row = new wxBoxSizer(wxHORIZONTAL);
        auto* ok_btn  = new wxButton(&dlg, wxID_OK, _("Close"));
        ok_btn->SetDefault();
        btn_row->AddStretchSpacer(1);
        btn_row->Add(ok_btn, 0, wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(12));
        root->Add(btn_row, 0, wxEXPAND);

        dlg.SetSizerAndFit(root);
        dlg.SetEscapeId(wxID_OK);
        dlg.CentreOnParent();
        dlg.ShowModal();
    }
}

namespace ui
{
    MainFrame::MainFrame() :
        wxFrame(nullptr, wxID_ANY, "LitRealm", wxDefaultPosition, wxDefaultSize, wxDEFAULT_FRAME_STYLE | wxTAB_TRAVERSAL)
    {
        SetMinSize(FromDIP(wxSize(760, 480)));
        SetSize(FromDIP(wxSize(1120, 720)));
        Centre(wxBOTH);

        // Load multi-size window icons.
        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        {
            wxLogNull    no_log;
            const auto   assets_dir = to_fs_path(executable.GetPath()) / "assets";
            wxIconBundle icons;

            for (const int size : {16, 32, 48, 64, 128, 256})
            {
                const auto icon_path = assets_dir / std::format("LitRealm_{0}x{0}.png", size);
                if (wxIcon icon{to_wx_string(icon_path), wxBITMAP_TYPE_PNG}; icon.IsOk())
                {
                    icons.AddIcon(icon);
                }
            }

            if (icons.IsEmpty())
            {
                icons.AddIcon(to_wx_string(assets_dir / "LitRealm.ico"), wxBITMAP_TYPE_ANY);
            }

            if (!icons.IsEmpty())
            {
                SetIcons(icons);
            }
        }

        build_menus();
        build_layout();

        // Restore saved window geometry and splitter position AFTER SplitVertically().
        wxPersistentRegisterAndRestore(this, "MainFrame");
        wxPersistentRegisterAndRestore(m_splitter, "MainSplitter");

        m_search_timer.SetOwner(this, ID_SEARCH_TIMER);
        m_load_timer.SetOwner(this, ID_LOAD_TIMER);
        m_cover_timer.SetOwner(this, ID_COVER_TIMER);
        m_banner_timer.SetOwner(this, ID_BANNER_TIMER);

        m_search_service = std::make_unique<SearchService>(this);
        m_cover_service  = std::make_unique<CoverService>(this);
        m_export_service = std::make_unique<ExportService>(this);

        // Load persisted preferences and perform one-time legacy view/show_deleted migration.
        wxConfigBase* config = wxConfigBase::Get();

        wxString theme_key;
        config->Read("ui/theme", &theme_key, "system");
        m_theme_mode = parse_theme_mode(theme_key.ToStdString(wxConvUTF8));

        wxString dbl_key;
        config->Read("ui/double_click_action", &dbl_key, "save");
        m_double_click = parse_double_click_action(dbl_key.ToStdString(wxConvUTF8));

        std::optional<bool> legacy_show_deleted;
        if (config->HasEntry("view/show_deleted"))
        {
            long val = 0;
            config->Read("view/show_deleted", &val, 0);
            legacy_show_deleted = (val != 0);
        }
        wxString raw_filter;
        config->Read("view/book_filter", &raw_filter, "");
        m_filter = migrate_legacy_book_filter(legacy_show_deleted, raw_filter.ToStdString(wxConvUTF8));
        if (legacy_show_deleted.has_value())
        {
            config->Write("view/book_filter", from_utf8(book_filter_mode_key(m_filter)));
            config->DeleteEntry("view/show_deleted");
            config->Flush();
        }

        long sort_col = 0;
        config->Read("view/sort_column", &sort_col, 0);
        if (sort_col >= 0 && sort_col <= 5)
        {
            m_sort_spec.column = static_cast<sort_column>(sort_col);
        }

        long sort_asc = 1;
        config->Read("view/sort_ascending", &sort_asc, 1);
        m_sort_spec.ascending = sort_asc != 0;
        m_list->SetSortIndicator(m_sort_spec);

        wxString saved_shares;
        if (config->Read("view/column_shares", &saved_shares))
        {
            if (const auto parsed = parse_column_shares(saved_shares.ToStdString(wxConvUTF8)))
            {
                m_list->set_column_shares(*parsed);
            }
        }
        m_list->set_on_shares_changed([this](const std::array<int, 6>& shares)
        {
            auto* cfg = wxConfigBase::Get();
            cfg->Write("view/column_shares", from_utf8(format_column_shares(shares)));
            cfg->Flush();
        });

        load_recent_libraries();

        m_toolbar->search_box()->Enable(false);
        m_list->Enable(false);

        // Bind menus & custom control events.
        Bind(wxEVT_MENU, &MainFrame::on_open_library, this, wxID_OPEN);
        Bind(wxEVT_MENU, &MainFrame::on_settings, this, wxID_PREFERENCES);
        Bind(wxEVT_MENU, &MainFrame::on_save_book, this, wxID_SAVE);
        Bind(wxEVT_MENU, &MainFrame::on_open_book, this, ID_OPEN_BOOK);
        Bind(wxEVT_MENU, &MainFrame::on_open_output_folder, this, ID_OPEN_OUTPUT_FOLDER);
        Bind(wxEVT_MENU, &MainFrame::on_clear_recent, this, ID_CLEAR_RECENT);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { on_filter_selected(book_filter_mode::active); }, ID_FILTER_ACTIVE);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { on_filter_selected(book_filter_mode::all); }, ID_FILTER_ALL);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { on_filter_selected(book_filter_mode::deleted); }, ID_FILTER_DELETED);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { navigate_search_history(-1); }, ID_SEARCH_BACK);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { navigate_search_history(1); }, ID_SEARCH_FORWARD);
        Bind(wxEVT_MENU, &MainFrame::on_reset_columns, this, ID_RESET_COLUMNS);
        Bind(wxEVT_MENU, &MainFrame::on_search_help, this, ID_SEARCH_HELP);
        Bind(wxEVT_MENU, &MainFrame::on_about, this, wxID_ABOUT);
        Bind(wxEVT_MENU, &MainFrame::on_exit, this, wxID_EXIT);

        Bind(wxEVT_MENU,
             [this](wxCommandEvent& ev)
             {
                 const int idx = ev.GetId() - ID_MENU_SAVE_AS_FIRST;
                 const auto formats = litrealm::export_formats();
                 if (idx >= 0 && static_cast<size_t>(idx) < formats.size())
                 {
                     save_selected_book(formats[static_cast<size_t>(idx)].format);
                 }
             },
             ID_MENU_SAVE_AS_FIRST,
             ID_MENU_SAVE_AS_FIRST + static_cast<int>(litrealm::export_formats().size()) - 1);

        Bind(wxEVT_MENU,
             &MainFrame::on_recent_library,
             this,
             ID_RECENT_FIRST,
             ID_RECENT_FIRST + static_cast<int>(max_recent_libraries) - 1);

        Bind(EVT_TACTILE_CLICK, &MainFrame::on_open_library, this, wxID_OPEN);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_save_book, this, wxID_SAVE);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_open_output_folder, this, ID_OPEN_OUTPUT_FOLDER);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_settings, this, wxID_PREFERENCES);
        Bind(EVT_TACTILE_CLICK, [this](wxCommandEvent&) { navigate_search_history(-1); }, ID_SEARCH_BACK);
        Bind(EVT_TACTILE_CLICK, [this](wxCommandEvent&) { navigate_search_history(1); }, ID_SEARCH_FORWARD);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_open_book, this, ID_OPEN_BUTTON);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_save_book, this, ID_SAVE_BUTTON);
        Bind(EVT_TACTILE_DROPDOWN, &MainFrame::on_save_dropdown, this, ID_SAVE_BUTTON);
        Bind(EVT_SEGMENTED_CHANGE,
             [this](wxCommandEvent& ev) { on_filter_selected(static_cast<book_filter_mode>(ev.GetInt())); },
             ID_TOOLBAR_FILTER);
        Bind(EVT_SEARCH_HELP, &MainFrame::on_search_help, this, ID_SEARCH_BOX);
        Bind(EVT_STATUS_FORMAT_CLICK, &MainFrame::on_status_format_click, this, ID_STATUS_BAR);
        Bind(EVT_BANNER_OPEN_FOLDER, [this](wxCommandEvent&)
        {
            m_banner_timer.Stop();
            const auto folder = m_banner->folder();
            m_banner->dismiss();
            open_folder_path(folder);
        });
        Bind(EVT_HERO_LINK_CLICK, &MainFrame::on_hero_link_clicked, this, ID_HERO_PANEL);

        Bind(wxEVT_TEXT, &MainFrame::on_search_text, this, ID_SEARCH_BOX);
        Bind(wxEVT_TEXT_ENTER, &MainFrame::on_search_enter, this, ID_SEARCH_BOX);
        Bind(wxEVT_SEARCHCTRL_CANCEL_BTN, &MainFrame::on_search_cancel, this, ID_SEARCH_BOX);
        Bind(wxEVT_TIMER, &MainFrame::on_search_timer, this, ID_SEARCH_TIMER);
        Bind(wxEVT_TIMER, &MainFrame::on_load_timer, this, ID_LOAD_TIMER);
        Bind(wxEVT_TIMER, &MainFrame::on_cover_timer, this, ID_COVER_TIMER);
        Bind(wxEVT_TIMER, &MainFrame::on_banner_timer, this, ID_BANNER_TIMER);
        Bind(EVT_SEARCH_RESULTS, &MainFrame::on_search_results, this);
        Bind(EVT_LIBRARY_LOADED, &MainFrame::on_library_loaded, this);
        Bind(EVT_COVER_READY, &MainFrame::on_cover_ready, this);
        Bind(EVT_EXPORT_PROGRESS, &MainFrame::on_export_progress, this);
        Bind(EVT_EXPORT_DONE, &MainFrame::on_export_done, this);
        Bind(wxEVT_SYS_COLOUR_CHANGED, &MainFrame::on_system_colour_changed, this);
        Bind(wxEVT_CHAR_HOOK, &MainFrame::on_char_hook, this);

        m_list->Bind(wxEVT_LIST_ITEM_SELECTED, &MainFrame::on_list_selected, this);
        m_list->Bind(wxEVT_LIST_ITEM_DESELECTED, &MainFrame::on_list_deselected, this);
        m_list->Bind(wxEVT_LIST_ITEM_ACTIVATED, &MainFrame::on_list_activated, this);
        m_list->Bind(wxEVT_LIST_COL_CLICK, &MainFrame::on_list_col_click, this);
        m_list->Bind(wxEVT_LIST_ITEM_RIGHT_CLICK, &MainFrame::on_list_right_click, this);
        m_details->Bind(wxEVT_HTML_LINK_CLICKED, &MainFrame::on_details_link_clicked, this);

        wxWindow* rows = m_list;
#ifdef __WXGTK__
        rows = m_list->GetTargetWindow(); // The generic list handles row clicks in its scroll target.
#endif
        rows->Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& event)
        {
            const long selected = m_list->GetSelectedBookIndex();
            int        flags    = 0;

            if (selected >= 0 && !m_loading && m_library && !event.HasModifiers()
                && m_list->HitTest(event.GetPosition(), flags) == selected)
            {
                if (const auto* book = m_list->GetBook(selected))
                {
                    remember_book(*book);
                }
            }

            event.Skip();
        });

        apply_theme();
        sync_filter_ui();
        update_action_states();
        set_placeholder();
    }

    MainFrame::~MainFrame()
    {
        // Drop raw pointers into m_library before releasing the collection.
        m_list->SetBooks({});

        m_load_progress.cancel.store(true, std::memory_order_relaxed);
        m_cache_write_cancel.store(true, std::memory_order_relaxed);

        m_search_timer.Stop();
        m_load_timer.Stop();
        m_cover_timer.Stop();
        m_banner_timer.Stop();

        if (m_search_service)
        {
            m_search_service->stop();
        }
        if (m_cover_service)
        {
            m_cover_service->stop();
        }
        if (m_export_service)
        {
            m_export_service->stop();
        }
        if (m_load_thread.joinable())
        {
            m_load_thread.join();
        }
        if (m_cache_write_thread.joinable())
        {
            m_cache_write_thread.join();
        }
    }

    void MainFrame::build_menus()
    {
        auto* menu_bar = new wxMenuBar();

        // File menu.
        m_fileMenu = new wxMenu();
        m_fileMenu->Append(wxID_OPEN, _("Open...") + "\tCtrl+O");

        m_recent_menu = new wxMenu();
        m_fileMenu->AppendSubMenu(m_recent_menu, _("Recent libraries"));
        m_fileMenu->AppendSeparator();

        m_fileMenu->Append(ID_OPEN_BOOK, _("Open book") + "\tCtrl+Enter");
        m_fileMenu->Append(wxID_SAVE, _("Save book") + "\tCtrl+S");

        m_save_as_menu = new wxMenu();
        const auto formats = litrealm::export_formats();
        for (size_t i = 0; i < formats.size(); ++i)
        {
            const auto& info = formats[i];
            m_save_as_menu->Append(ID_MENU_SAVE_AS_FIRST + static_cast<int>(i),
                                   wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
        }
        m_fileMenu->AppendSubMenu(m_save_as_menu, _("Save as..."));

        m_fileMenu->Append(ID_OPEN_OUTPUT_FOLDER, _("Open output folder") + "\tCtrl+Shift+O");
        m_fileMenu->AppendSeparator();
        m_fileMenu->Append(wxID_PREFERENCES, _("Settings...") + "\tCtrl+,");
        m_fileMenu->AppendSeparator();
#ifdef _WIN32
        m_fileMenu->Append(wxID_EXIT, _("Exit") + "\tAlt+F4");
#else
        m_fileMenu->Append(wxID_EXIT, _("Exit") + "\tCtrl+Q");
#endif
        menu_bar->Append(m_fileMenu, _("File"));

        // View menu.
        m_viewMenu = new wxMenu();
        m_viewMenu->AppendRadioItem(ID_FILTER_ACTIVE, _("Active only"));
        m_viewMenu->AppendRadioItem(ID_FILTER_ALL, _("All books"));
        m_viewMenu->AppendRadioItem(ID_FILTER_DELETED, _("Deleted only"));
        m_viewMenu->AppendSeparator();
        m_viewMenu->Append(ID_SEARCH_BACK, _("Search back") + "\tAlt+Left");
        m_viewMenu->Append(ID_SEARCH_FORWARD, _("Search forward") + "\tAlt+Right");
        m_viewMenu->AppendSeparator();
        m_viewMenu->Append(ID_RESET_COLUMNS, _("Reset column widths"));
        menu_bar->Append(m_viewMenu, _("View"));

        // Help menu.
        m_helpMenu = new wxMenu();
        m_helpMenu->Append(ID_SEARCH_HELP, _("Search syntax and shortcuts...") + "\tF1");
        m_helpMenu->AppendSeparator();
        m_helpMenu->Append(wxID_ABOUT, _("About LitRealm..."));
        menu_bar->Append(m_helpMenu, _("Help"));

        SetMenuBar(menu_bar);
    }

    void MainFrame::build_layout()
    {
        auto* root = new wxBoxSizer(wxVERTICAL);

        // 1. Unified Variant A metallic/graphite toolbar.
        m_toolbar = new UnifiedToolbar(this,
                                       wxID_OPEN,
                                       wxID_SAVE,
                                       ID_OPEN_OUTPUT_FOLDER,
                                       wxID_PREFERENCES,
                                       ID_TOOLBAR_FILTER,
                                       ID_SEARCH_BACK,
                                       ID_SEARCH_FORWARD,
                                       ID_SEARCH_BOX);
        root->Add(m_toolbar, 0, wxEXPAND);

        // 2. Non-blocking save notification banner.
        m_banner = new TactileBanner(this);
        root->Add(m_banner, 0, wxEXPAND);

        // 3. Main split view: BookListCtrl on left, Variant A Book Inspector on right.
        m_splitter = new TactileSplitter(this);
        m_splitter->SetMinimumPaneSize(FromDIP(300));

        m_listPanel = new wxPanel(m_splitter, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
        m_list      = new BookListCtrl(m_listPanel);
        auto* list_sizer = new wxBoxSizer(wxVERTICAL);
        list_sizer->Add(m_list, 1, wxEXPAND);
        m_listPanel->SetSizer(list_sizer);

        m_detailsPanel = new wxPanel(m_splitter, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
        auto* details_sizer = new wxBoxSizer(wxVERTICAL);

        m_hero = new BookHeroPanel(m_detailsPanel);
        m_hero->SetId(ID_HERO_PANEL);
        m_hero->Hide();
        details_sizer->Add(m_hero, 0, wxEXPAND);

        m_heroDivider = new wxPanel(m_detailsPanel, wxID_ANY, wxDefaultPosition, wxSize(-1, 1), wxBORDER_NONE);
        m_heroDivider->SetMinSize(wxSize(-1, 1));
        m_heroDivider->Hide();
        details_sizer->Add(m_heroDivider, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(12));

        m_details = new wxHtmlWindow(m_detailsPanel, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxHW_SCROLLBAR_AUTO | wxBORDER_NONE);
        m_details->SetBorders(12);
        m_details->SetCanFocus(false);
        details_sizer->Add(m_details, 1, wxEXPAND);

        // Pinned bottom inspector action bar.
        m_actionBar = new wxPanel(m_detailsPanel, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
        auto* act_sizer = new wxBoxSizer(wxHORIZONTAL);
        act_sizer->AddStretchSpacer(1);
        m_openBookBtn = new TactileButton(m_actionBar, ID_OPEN_BUTTON, _("Open"), icon_id::open_book, false, false, false);
        m_openBookBtn->SetToolTip(_("Open book in system reader (Ctrl+Enter)"));
        m_saveBtn = new TactileButton(m_actionBar, ID_SAVE_BUTTON, _("Save book"), icon_id::save_book, true, true, false);
        m_saveBtn->SetToolTip(_("Save in default format, or click the arrow to choose another format"));

        act_sizer->Add(m_openBookBtn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
        act_sizer->Add(m_saveBtn, 0, wxALIGN_CENTER_VERTICAL);
        auto* act_outer = new wxBoxSizer(wxVERTICAL);
        act_outer->Add(act_sizer, 0, wxEXPAND | wxALL, FromDIP(10));
        m_actionBar->SetSizer(act_outer);
        m_actionBar->Bind(wxEVT_SIZE, [this](wxSizeEvent& e)
        {
            fit_action_bar();
            e.Skip();
        });
        details_sizer->Add(m_actionBar, 0, wxEXPAND);

        m_detailsPanel->SetSizer(details_sizer);
        m_splitter->SplitVertically(m_listPanel, m_detailsPanel, FromDIP(680));
        root->Add(m_splitter, 1, wxEXPAND);

        // 4. Finder-style bottom status bar.
        m_statusBar = new TactileStatusBar(this, ID_STATUS_BAR);
        root->Add(m_statusBar, 0, wxEXPAND);

        SetSizer(root);
        Layout();
    }

    void MainFrame::apply_theme()
    {
        const bool is_dark = resolve_is_dark(m_theme_mode, detect_system_dark());
        m_palette          = make_theme_palette(is_dark);

        SetBackgroundColour(m_palette.inspector_bg);
        m_toolbar->apply_theme(m_palette);
        m_banner->apply_theme(m_palette);
        m_splitter->apply_theme(m_palette);
        m_listPanel->SetBackgroundColour(m_palette.list_bg);
        m_list->apply_theme(m_palette);
        m_detailsPanel->SetBackgroundColour(m_palette.inspector_bg);
        m_hero->apply_theme(m_palette);
        m_heroDivider->SetBackgroundColour(m_palette.inspector_divider);
        m_actionBar->SetBackgroundColour(m_palette.inspector_bg);
        m_openBookBtn->apply_theme(m_palette);
        m_saveBtn->apply_theme(m_palette);
        m_statusBar->apply_theme(m_palette);

        const wxPoint scroll = m_details->GetViewStart();
        render_details_html();
        m_details->Scroll(scroll);
        Refresh(false);
    }

    void MainFrame::open_library(const std::filesystem::path& path)
    {
        request_library(path);
    }

    void MainFrame::open_last_library()
    {
        wxString last_path;
        wxConfigBase::Get()->Read("library/inpx_path", &last_path);

        if (last_path.empty())
        {
            return;
        }

        const auto      path = to_fs_path(last_path);
        std::error_code ec;

        if (std::filesystem::exists(path, ec))
        {
            request_library(path);
        }
    }

    void MainFrame::sync_filter_ui()
    {
        if (auto* item = m_viewMenu->FindItem(ID_FILTER_ACTIVE))
        {
            item->Check(m_filter == book_filter_mode::active);
        }
        if (auto* item = m_viewMenu->FindItem(ID_FILTER_ALL))
        {
            item->Check(m_filter == book_filter_mode::all);
        }
        if (auto* item = m_viewMenu->FindItem(ID_FILTER_DELETED))
        {
            item->Check(m_filter == book_filter_mode::deleted);
        }
        if (m_toolbar && m_toolbar->filter())
        {
            m_toolbar->filter()->set_mode(m_filter);
        }
    }

    void MainFrame::save_view_settings()
    {
        wxConfigBase* config = wxConfigBase::Get();
        config->Write("view/book_filter", from_utf8(book_filter_mode_key(m_filter)));
        config->Write("view/sort_column", static_cast<long>(m_sort_spec.column));
        config->Write("view/sort_ascending", static_cast<long>(m_sort_spec.ascending));
        config->Flush();
    }

    void MainFrame::set_placeholder()
    {
        m_selected_book = nullptr;
        m_cover_timer.Stop();
        m_toolbar->search_box()->ChangeValue(wxEmptyString);
        SetTitle("LitRealm");

        if (m_cover_service)
        {
            m_cover_service->cancel();
        }

        m_hero->clear();
        m_hero->Hide();
        m_heroDivider->Hide();
        m_detailsPanel->Layout();

        m_list->SetBooks({});
        m_list->Enable(false);
        m_toolbar->search_box()->Enable(false);

        set_result_summary(_("Open a library to start"));
        set_status_message(wxEmptyString);
        set_right_status(_("No library loaded"));

        set_details_html("<h2>" + html_escape(_("LitRealm")) + "</h2><p>"
                         + html_escape(_("Open an INPX library to browse, search, and convert books.")) + "</p>");

        update_action_states();
    }

    void MainFrame::on_open_library(wxCommandEvent&)
    {
        if (m_loading)
        {
            return;
        }

        wxConfigBase* config = wxConfigBase::Get();
        wxString      last_path;
        config->Read("library/inpx_path", &last_path);

        wxFileDialog dialog{this,
                            _("Open INPX library"),
                            last_path.empty() ? wxString{} : wxFileName{last_path}.GetPath(),
                            wxEmptyString,
                            // TRANSLATORS: Keep the file patterns (*.inpx, *.*) unchanged; translate only the
                            // descriptions before each '|'.
                            _("INPX files (*.inpx)|*.inpx|All files (*.*)|*.*"),
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST};

        if (dialog.ShowModal() == wxID_OK)
        {
            load_library(to_fs_path(dialog.GetPath()));
        }
    }

    void MainFrame::load_library(const std::filesystem::path& path)
    {
        if (m_loading || m_load_thread.joinable())
        {
            return;
        }

        std::error_code ec;
        if (!std::filesystem::exists(path, ec))
        {
            wxMessageBox(_("The selected INPX file does not exist."), _("Open library"), wxOK | wxICON_ERROR, this);
            return;
        }

        m_loading = true;
        m_search_timer.Stop();
        m_search_service->cancel();
        clear_details();
        m_load_progress.cancel.store(false, std::memory_order_relaxed);
        m_load_progress.files_done.store(0);
        m_load_progress.books.store(0);
        m_load_progress.files_total.store(0);

        m_toolbar->search_box()->Enable(false);
        m_list->Enable(false);
        update_action_states();

        set_result_summary(_("Loading library..."));
        set_status_message(wxEmptyString);
        set_right_status(to_wx_string(path.filename()));
        m_load_timer.Start(100);

        auto absolute_path = std::filesystem::absolute(path, ec);

        try
        {
            const sort_spec load_sort  = m_sort_spec;
            const auto      final_path = ec ? path : std::move(absolute_path);
            const auto      cache_path = litrealm::index_cache_path(final_path, user_cache_root() / "cache");
            m_load_thread = std::jthread([this, path = final_path, cache_path, load_sort]
            {
                auto result        = std::make_shared<load_result>();
                result->path       = path;
                result->cache_path = cache_path;
                result->sort       = load_sort;

                try
                {
                    std::expected<litrealm::book_collection, std::string> loaded = std::unexpected{"cache miss"};

                    try
                    {
                        loaded = litrealm::load_index_cache(path, cache_path, &m_load_progress.cancel);
                    }
                    catch (const std::exception& e)
                    {
                        std::println("Index cache read threw: {}", e.what());
                        loaded = std::unexpected{e.what()};
                    }
                    catch (...)
                    {
                        loaded = std::unexpected{"unknown cache error"};
                    }

                    if (loaded)
                    {
                        result->from_cache = true;
                        std::println("Loaded index cache: {}", litrealm::path_to_utf8(cache_path));
                    }
                    else if (m_load_progress.cancel.load(std::memory_order_relaxed))
                    {
                        result->error = litrealm::load_cancelled;
                    }
                    else
                    {
                        litrealm::inpx_loader loader;
                        loaded = loader.load(path, &m_load_progress);
                    }

                    if (!result->error.empty())
                    {
                        // Cancelled during cache read.
                    }
                    else if (!loaded)
                    {
                        result->error = loaded.error();
                    }
                    else
                    {
                        result->collection = std::make_shared<litrealm::book_collection>(std::move(*loaded));
                        result->catalog    = make_sorted_catalog(*result->collection, load_sort, &m_load_progress.cancel);

                        if (m_load_progress.cancel.load(std::memory_order_relaxed))
                        {
                            result->collection.reset();
                            result->catalog.clear();
                            result->error = litrealm::load_cancelled;
                        }
                    }
                }
                catch (const std::exception& e)
                {
                    result->error = e.what();
                }
                catch (...)
                {
                    result->error = "unknown library load error";
                }

                auto* event = new wxThreadEvent{EVT_LIBRARY_LOADED};
                event->SetPayload(result);
                wxQueueEvent(this, event);
            });
        }
        catch (const std::exception& e)
        {
            std::println("Can not start the library load thread: {}", e.what());
            m_loading = false;
            m_load_timer.Stop();

            if (m_library)
            {
                m_toolbar->search_box()->Enable(true);
                m_list->Enable(true);
                set_status_message(_("Library loaded"));
                update_library_status();
                apply_filter();
            }
            else
            {
                set_placeholder();
            }

            update_action_states();
            wxMessageBox(from_utf8(e.what()), _("Library load failed"), wxOK | wxICON_ERROR, this);
        }
    }

    void MainFrame::request_library(const std::filesystem::path& path)
    {
        if (m_loading || m_load_thread.joinable())
        {
            m_pending_library_path = path;
            m_load_progress.cancel.store(true, std::memory_order_relaxed);
            return;
        }

        if (path.empty())
        {
            clear_library();
        }
        else
        {
            load_library(path);
        }
    }

    void MainFrame::apply_pending_library()
    {
        if (!m_pending_library_path)
        {
            return;
        }

        const auto path = std::move(*m_pending_library_path);
        m_pending_library_path.reset();

        if (path.empty())
        {
            clear_library();
        }
        else
        {
            load_library(path);
        }
    }

    void MainFrame::clear_library()
    {
        m_search_timer.Stop();
        m_search_service->cancel();
        m_cache_write_cancel.store(true, std::memory_order_relaxed);
        if (m_cover_service)
        {
            m_cover_service->clear_cache();
        }
        m_hero->clear_cover_cache();

        m_list->SetBooks({});
        m_library.reset();
        m_catalog.clear();
        m_current_query.clear();
        clear_search_history();
        set_placeholder();

        wxConfigBase* config = wxConfigBase::Get();
        config->Write("library/inpx_path", wxString{});
        config->Flush();
    }

    void MainFrame::set_result_summary(const wxString& text)
    {
        m_result_summary = text;
        update_status_left();
    }

    void MainFrame::set_status_message(const wxString& text)
    {
        m_status_message = text;
        update_status_left();
    }

    void MainFrame::set_right_status(const wxString& text)
    {
        m_statusBar->set_right_text(text);
    }

    void MainFrame::update_status_left()
    {
        if (!m_library || m_loading)
        {
            wxString left = m_result_summary;
            if (!m_status_message.empty())
            {
                if (!left.empty()) left += " | ";
                left += m_status_message;
            }
            m_statusBar->set_left_text(left);
            return;
        }

        wxString left = m_result_summary;
        const size_t sel = m_list ? m_list->GetSelectedCount() : 0;
        if (sel > 1)
        {
            if (!left.empty()) left += wxString::FromUTF8(" \xC2\xB7 ");
            left += wxString::Format(_("Selected: %s"), format_count(sel));
        }
        if (!m_status_message.empty())
        {
            if (!left.empty()) left += " | ";
            left += m_status_message;
        }
        m_statusBar->set_left_text(left);
    }

    void MainFrame::update_library_status()
    {
        update_status_left();

        if (!m_library)
        {
            return;
        }

        wxString status = _("Library");
        if (!m_library->collection_name.empty())
        {
            status = from_utf8(m_library->collection_name);
        }

        if (!m_library->version.empty())
        {
            status += " " + from_utf8(m_library->version);
        }

        if (!m_library->failed_items.empty())
        {
            const auto skipped = m_library->failed_items.size();
            status += " | "
                      + wxString::Format(wxPLURAL("%s item skipped", "%s items skipped", static_cast<int>(skipped)),
                                         format_count(skipped));
        }

        set_right_status(status);
    }

    void MainFrame::on_load_timer(wxTimerEvent&)
    {
        if (!m_loading)
        {
            m_load_timer.Stop();
            return;
        }

        const size_t done  = m_load_progress.files_done.load();
        const size_t total = m_load_progress.files_total.load();
        const size_t books = m_load_progress.books.load();

        if (total > 0 && done >= total)
        {
            set_result_summary(_("Preparing catalog..."));
        }
        else
        {
            set_result_summary(wxString::Format(wxPLURAL("Loading %s/%s, %s book", "Loading %s/%s, %s books", static_cast<int>(books)),
                                                format_count(done),
                                                format_count(total),
                                                format_count(books)));
        }
    }

    void MainFrame::on_library_loaded(wxThreadEvent& event)
    {
        m_load_timer.Stop();
        m_loading = false;

        if (m_load_thread.joinable())
        {
            m_load_thread.join();
        }

        const auto result = event.GetPayload<std::shared_ptr<load_result>>();

        if (!result)
        {
            update_action_states();
            apply_pending_library();
            return;
        }

        if (!result->error.empty())
        {
            if (result->error == litrealm::load_cancelled && m_pending_library_path)
            {
                update_action_states();
                apply_pending_library();
                return;
            }

            std::println("Library load failed: {}", result->error);
            wxMessageBox(from_utf8(result->error), _("Library load failed"), wxOK | wxICON_ERROR, this);
            set_status_message(_("Library load failed"));

            if (m_library)
            {
                m_toolbar->search_box()->Enable(true);
                m_list->Enable(true);
                update_library_status();
                apply_filter();
            }
            else
            {
                set_placeholder();
            }

            update_action_states();
            apply_pending_library();
            return;
        }

        m_search_timer.Stop();
        clear_details();
        m_search_service->cancel();
        if (m_cover_service)
        {
            m_cover_service->clear_cache();
        }
        m_hero->clear_cover_cache();
        m_list->SetBooks({});

        m_library           = result->collection;
        m_catalog           = std::move(result->catalog);
        m_catalog_sort_spec = result->sort;

        std::println("Loaded {} books", m_catalog.size());

        m_toolbar->search_box()->ChangeValue(wxEmptyString);
        m_current_query.clear();
        clear_search_history();
        m_toolbar->search_box()->Enable(true);
        m_list->Enable(true);

        set_status_message(_("Library loaded"));
        update_library_status();

        wxString title = "LitRealm";
        if (!m_library->collection_name.empty())
        {
            title += " - " + from_utf8(m_library->collection_name);
        }
        SetTitle(title);

        wxConfigBase::Get()->Write("library/inpx_path", to_wx_string(result->path));
        wxConfigBase::Get()->Flush();
        add_recent_library(result->path);

        if (!result->from_cache && m_library && !result->cache_path.empty())
        {
            m_cache_write_cancel.store(true, std::memory_order_relaxed);
            if (m_cache_write_thread.joinable())
            {
                m_cache_write_thread.join();
            }

            m_cache_write_cancel.store(false, std::memory_order_relaxed);
            std::shared_ptr<const litrealm::book_collection> const_lib = m_library;
            const auto                                       cp        = result->cache_path;

            m_cache_write_thread = std::jthread([this, const_lib = std::move(const_lib), cp]
            {
                if (const auto saved = litrealm::save_index_cache(*const_lib, cp, &m_cache_write_cancel); !saved)
                {
                    std::println("Index cache save skipped/failed: {}", saved.error());
                }
            });
        }

        apply_filter();
        update_action_states();
        m_toolbar->search_box()->SetFocus();
        apply_pending_library();
    }

    void MainFrame::on_search_text(wxCommandEvent&)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        m_search_timer.StartOnce(200);
    }

    void MainFrame::on_search_enter(wxCommandEvent&)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        m_search_timer.Stop();
        start_search();
    }

    void MainFrame::on_search_cancel(wxCommandEvent&)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        m_search_timer.Stop();
        m_search_service->cancel();
        m_toolbar->search_box()->ChangeValue(wxEmptyString);
        m_current_query.clear();
        apply_filter();
    }

    void MainFrame::on_search_timer(wxTimerEvent&)
    {
        start_search();
    }

    void MainFrame::show_short_query_hint()
    {
        clear_details();
        m_list->SetBooks({});
        set_result_summary(_("Type at least 3 characters in each word"));
        set_status_message(wxEmptyString);
        set_details_html("<p>" + html_escape(_("Type at least 3 characters in each word to search.")) + "</p>");
        update_action_states();
    }

    void MainFrame::start_search()
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const std::string           query  = m_toolbar->search_box()->GetValue().ToStdString(wxConvUTF8);
        const litrealm::search_query parsed = litrealm::parse_search_query(query);

        m_search_service->cancel();

        if (!parsed.has_any_non_space)
        {
            m_current_query.clear();
            apply_filter();
            return;
        }

        if (!parsed.is_runnable())
        {
            m_current_query = query;
            show_short_query_hint();
            return;
        }

        m_current_query = query;
        if (!m_navigating_history)
        {
            record_search_history(query);
        }
        set_result_summary(_("Searching..."));
        set_status_message(wxEmptyString);

        litrealm::books_filter filter = litrealm::books_filter::active;
        switch (m_filter)
        {
        case book_filter_mode::all:
            filter = litrealm::books_filter::all;
            break;
        case book_filter_mode::deleted:
            filter = litrealm::books_filter::deleted;
            break;
        case book_filter_mode::active:
            break;
        }

        m_search_service->search(m_library, query, {.filter = filter}, m_sort_spec);
    }

    void MainFrame::on_search_results(wxThreadEvent& event)
    {
        const auto result = event.GetPayload<std::shared_ptr<search_result>>();

        if (m_loading || !result || result->generation != m_search_service->generation())
        {
            return;
        }

        if (result->catalog_sort)
        {
            if (result->error.empty())
            {
                m_catalog           = std::move(result->books);
                m_catalog_sort_spec = result->sort;
                apply_filter();
                set_status_message(wxString::Format(_("Sorted in %.0f ms"), result->elapsed_ms));
            }
            return;
        }

        if (!result->error.empty())
        {
            std::println("Search \"{}\" failed: {}", result->query, result->error);
            set_result_summary(_("Search failed") + ": " + from_utf8(result->error));
            set_status_message(wxEmptyString);
            set_book_list({});
            return;
        }

        const size_t count = result->books.size();
        std::println("Search \"{}\": {} matches, {:.0f} ms", result->query, count, result->elapsed_ms);

        set_book_list(std::move(result->books));

        if (count == 0)
        {
            set_result_summary(_("No books found"));
            set_details_html("<p>" + html_escape(_("No books match the query.")) + "</p>");
        }
        else
        {
            set_result_summary(wxString::Format(wxPLURAL("Found %s book", "Found %s books", static_cast<int>(count)),
                                                format_count(count)));
        }

        set_status_message(wxString::Format(_("Search finished in %.0f ms"), result->elapsed_ms));
    }

    void MainFrame::apply_filter()
    {
        if (m_loading || !m_library)
        {
            return;
        }

        if (!m_current_query.empty())
        {
            start_search();
            return;
        }

        if (m_catalog_sort_spec != m_sort_spec)
        {
            set_status_message(_("Sorting..."));
            m_search_service->sort_catalog(m_library, m_sort_spec);
            return;
        }

        std::vector<const litrealm::book_item*> visible;
        visible.reserve(m_catalog.size());

        for (const auto* book : m_catalog)
        {
            if (m_filter == book_filter_mode::active && book->is_deleted)
            {
                continue;
            }
            if (m_filter == book_filter_mode::deleted && !book->is_deleted)
            {
                continue;
            }
            visible.push_back(book);
        }

        const size_t shown = visible.size();
        set_book_list(std::move(visible));

        std::println("Catalog filter: {} books visible of {}", shown, m_catalog.size());

        wxString summary = wxString::Format(_("Shown %s of %s"), format_count(shown), format_count(m_catalog.size()));
        if (m_filter == book_filter_mode::active && m_catalog.size() > shown)
        {
            // TRANSLATORS: %s is the number of books hidden by the Active only filter.
            summary += wxString::Format(_(" (%s hidden as deleted)"), format_count(m_catalog.size() - shown));
        }
        set_result_summary(summary);
    }

    void MainFrame::set_book_list(std::vector<const litrealm::book_item*> books)
    {
        long selected = 0;

        if (!books.empty())
        {
            const auto*  config = wxConfigBase::Get();
            wxString     saved_path;
            wxLongLong_t saved_id{};

            if (config->Read("library/selected_book_path", &saved_path) && same_library(saved_path, m_library->inpx_path)
                && config->Read("library/selected_book_id", &saved_id))
            {
                const auto saved = std::ranges::find(books, saved_id, &litrealm::book_item::unique_id);
                if (saved != books.end())
                {
                    selected = static_cast<long>(saved - books.begin());
                }
            }
        }

        wxEventBlocker block_selection(m_list, wxEVT_LIST_ITEM_SELECTED);
        wxEventBlocker block_deselection(m_list, wxEVT_LIST_ITEM_DESELECTED);

        m_list->ClearSelection();
        m_list->SetBooks(std::move(books));

        if (const auto* book = m_list->GetBook(selected))
        {
            m_list->Select(selected);
            m_list->Focus(selected);
            m_list->EnsureVisible(selected);
            update_details(*book);
        }
        else
        {
            clear_details();
        }

        update_action_states();
        update_status_left();
    }

    void MainFrame::set_details_html(wxString html)
    {
        m_details_html = std::move(html);
        m_details_annotation.clear();
        render_details_html();
    }

    void MainFrame::render_details_html()
    {
        const wxString background = m_palette.inspector_bg.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString text       = m_palette.inspector_text.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString link       = m_palette.inspector_link.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString muted      = m_palette.inspector_muted.GetAsString(wxC2S_HTML_SYNTAX);

        wxString details_body = m_details_html;
        // Resolve the muted color token on each render so live theme switches update metadata labels.
        details_body.Replace("color=\"__LITREALM_MUTED__\"", "color=\"" + muted + "\"");

        // Annotation is rendered FIRST so it is immediately visible above technical file metadata.
        m_details->SetPage("<html><body bgcolor=\"" + background + "\" text=\"" + text + "\" link=\"" + link + "\">"
                           + m_details_annotation + details_body + "</body></html>");
    }

    void MainFrame::on_system_colour_changed(wxSysColourChangedEvent& event)
    {
        // Always re-apply theme via CallAfter so child propagation (wxListMainWindow::OnSysColourChanged)
        // never clobbers BookListCtrl colors in System, Classic Light, or Classic Dark modes.
        CallAfter([this] { apply_theme(); });
        event.Skip();
    }

    void MainFrame::clear_details()
    {
        m_selected_book = nullptr;
        m_cover_timer.Stop();

        if (m_cover_service)
        {
            m_cover_service->cancel();
        }

        m_hero->clear();
        m_hero->Hide();
        m_heroDivider->Hide();
        m_detailsPanel->Layout();

        set_details_html("<p>" + html_escape(_("Select a book to see its details.")) + "</p>");
        update_action_states();
    }

    void MainFrame::update_details(const litrealm::book_item& book)
    {
        m_selected_book = &book;
        m_cover_timer.Stop();

        if (m_cover_service)
        {
            m_cover_service->cancel();
        }

        const auto hero_state = m_hero->set_book(book);
        m_hero->Show();
        m_heroDivider->Show();

        // Build bottom technical details & keywords (Annotation will appear above this block).
        // Use a sentinel color attribute resolved in render_details_html() so live theme switches recolor labels.
        const wxString mut = "__LITREALM_MUTED__";
        wxString       html;

        // Keywords: split on ',' / ';', linkify only runnable queries (>=3 codepoints).
        const auto keywords = split_keywords(book.keywords);
        if (!keywords.empty())
        {
            html += "<p><font size=\"-1\" color=\"" + mut + "\"><b>" + html_escape(_("Keywords")) + ":</b></font> ";
            for (size_t i = 0; i < keywords.size(); ++i)
            {
                if (i > 0)
                {
                    html += ", ";
                }
                const std::string quoted = litrealm::quote_query_value(keywords[i]);
                if (litrealm::parse_search_query(quoted).is_runnable())
                {
                    html += "<a href=\"litrealm://keyword/" + url_encode_utf8(keywords[i]) + "\">"
                            + html_escape(from_utf8(keywords[i])) + "</a>";
                }
                else
                {
                    html += html_escape(from_utf8(keywords[i]));
                }
            }
            html += "</p>";
        }

        html += "<table cellpadding=\"2\" cellspacing=\"0\">";
        auto add_row_raw = [&html, &mut](const wxString& label, const wxString& raw_html)
        {
            if (raw_html.empty()) return;
            html += "<tr><td valign=\"top\" nowrap><font size=\"-1\" color=\"" + mut + "\"><b>"
                    + html_escape(label) + "</b></font></td><td><font size=\"-1\">"
                    + raw_html + "</font></td></tr>";
        };
        auto add_row = [&add_row_raw](const wxString& label, const wxString& value)
        {
            if (value.empty()) return;
            add_row_raw(label, html_escape(value));
        };

        if (hero_state.authors_truncated)
        {
            wxString all_authors;
            for (size_t i = 0; i < book.authors.size(); ++i)
            {
                if (i > 0) all_authors += ", ";
                const std::string full = book.authors[i].full_name();
                all_authors += "<a href=\"litrealm://author/" + url_encode_utf8(full) + "\">"
                               + html_escape(from_utf8(full)) + "</a>";
            }
            add_row_raw(_("Authors"), all_authors);
        }

        if (hero_state.genres_truncated)
        {
            wxString all_genres;
            for (size_t i = 0; i < book.genres.size(); ++i)
            {
                if (i > 0) all_genres += ", ";
                all_genres += "<a href=\"litrealm://genre/" + url_encode_utf8(book.genres[i]) + "\">"
                              + html_escape(from_utf8(book.genres[i])) + "</a>";
            }
            add_row_raw(_("Genres"), all_genres);
        }

        add_row(_("Date"), format_date(book));

        wxString file = from_utf8(book.file.name);
        if (!file.empty())
        {
            wxString ext = from_utf8(book.file.ext);
            while (ext.StartsWith(".")) ext = ext.Mid(1);
            if (!ext.empty())
            {
                if (!file.EndsWith(".")) file += ".";
                file += ext;
            }
        }
        add_row(_("File"), file);

        if (m_library && book.source < m_library->source_archives.size())
        {
            add_row(_("Archive"), to_wx_string(m_library->source_archives[book.source].filename()));
        }

        add_row(_("LibID"), wxString::Format("%u", book.unique_id));

        if (m_library && !m_library->collection_name.empty())
        {
            wxString collection = from_utf8(m_library->collection_name);
            if (!m_library->version.empty())
            {
                collection += " " + from_utf8(m_library->version);
            }
            add_row(_("Collection"), collection);
        }

        html += "</table>";

        m_details_html = std::move(html);
        m_details_annotation.clear();

        // Check LRU cache synchronously to avoid the 150ms cover/annotation blink on revisited books.
        if (const auto cached = m_cover_service ? m_cover_service->try_get_cached(book.unique_id) : std::nullopt)
        {
            if (!cached->annotation_html.empty())
            {
                m_details_annotation = "<h4>" + html_escape(_("Annotation")) + "</h4>"
                                       + from_utf8(cached->annotation_html) + "<hr>";
            }
            if (cached->error.empty() && !cached->bytes.empty())
            {
                m_hero->set_cover(book.unique_id, cached->bytes);
            }
            else
            {
                m_hero->clear_cover();
            }
        }
        else
        {
            m_hero->clear_cover();
            m_cover_timer.StartOnce(150);
        }

        render_details_html();
        m_details->Scroll(0, 0);
        m_detailsPanel->Layout();
        update_action_states();
    }

    void MainFrame::request_cover()
    {
        if (m_library && m_selected_book)
        {
            m_cover_service->request(m_library, *m_selected_book);
        }
    }

    void MainFrame::on_list_selected(wxListEvent& event)
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const long  index = event.GetIndex() >= 0 ? event.GetIndex() : m_list->GetSelectedBookIndex();
        const auto* book  = m_list->GetBook(index);

        if (!book)
        {
            clear_details();
        }
        else if (book != m_selected_book)
        {
            remember_book(*book);
            update_details(*book);
        }

        update_action_states();
        update_status_left();
    }

    void MainFrame::on_list_deselected(wxListEvent&)
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const size_t count = m_list->GetSelectedCount();

        if (count == 0)
        {
            clear_details();
        }
        else
        {
            const long  focused = m_list->GetFocusedItem();
            const long  index   = (focused >= 0 && m_list->IsSelected(focused)) ? focused : m_list->GetSelectedBookIndex();
            const auto* book    = m_list->GetBook(index);

            if (book && book != m_selected_book)
            {
                update_details(*book);
            }
        }

        update_action_states();
        update_status_left();
    }

    void MainFrame::update_action_states()
    {
        const size_t count       = m_list ? m_list->GetSelectedCount() : 0;
        const bool   has_book    = (m_library != nullptr && !m_loading && (count > 0 || m_selected_book != nullptr));
        const bool   can_open    = has_book && count <= 1 && m_selected_book != nullptr;
        const auto   fmt         = configured_export_format();
        const auto   short_fmt   = short_export_format_label(fmt);
        const bool   can_back    = !m_loading && m_library && m_search_history_index > 1;
        const bool   can_forward = !m_loading && m_library && m_search_history_index < m_search_history.size();

        m_toolbar->set_open_enabled(!m_loading);
        m_toolbar->set_save_enabled(has_book);
        m_toolbar->set_history_enabled(can_back, can_forward);

        if (auto* item = m_fileMenu->FindItem(wxID_OPEN))
        {
            item->Enable(!m_loading);
        }
        if (auto* item = m_fileMenu->FindItem(ID_OPEN_BOOK))
        {
            item->Enable(can_open);
        }
        if (auto* item = m_fileMenu->FindItem(wxID_SAVE))
        {
            item->Enable(has_book);
            const wxString menu_lbl =
                count > 1
                    ? wxString::Format(wxPLURAL("Save %s book", "Save %s books", static_cast<int>(count)), format_count(count))
                    : _("Save book");
            item->SetItemLabel(menu_lbl + "\tCtrl+S");
        }
        if (m_save_as_menu)
        {
            const size_t n = litrealm::export_formats().size();
            for (size_t i = 0; i < n; ++i)
            {
                if (auto* item = m_save_as_menu->FindItem(ID_MENU_SAVE_AS_FIRST + static_cast<int>(i)))
                {
                    item->Enable(has_book);
                }
            }
        }

        if (auto* item = m_viewMenu->FindItem(ID_SEARCH_BACK))
        {
            item->Enable(can_back);
        }
        if (auto* item = m_viewMenu->FindItem(ID_SEARCH_FORWARD))
        {
            item->Enable(can_forward);
        }

        m_openBookBtn->Enable(can_open);
        m_saveBtn->Enable(has_book);
        if (count > 1)
        {
            m_saveBtn->set_button_label(
                wxString::Format(wxPLURAL("Save %s book (%s)", "Save %s books (%s)", static_cast<int>(count)),
                                 format_count(count),
                                 short_fmt));
        }
        else
        {
            m_saveBtn->set_button_label(wxString::Format(_("Save as %s"), short_fmt));
        }

        m_statusBar->set_format_label(short_fmt);
        fit_action_bar();
        m_actionBar->Layout();
    }

    void MainFrame::fit_action_bar()
    {
        if (!m_actionBar || !m_openBookBtn || !m_saveBtn)
        {
            return;
        }
        const int avail = m_actionBar->GetClientSize().x - FromDIP(20);
        if (avail <= 0)
        {
            return;
        }
        const wxSize open_best = m_openBookBtn->GetBestSize();
        const wxSize save_best = m_saveBtn->GetBestSize();
        const int    max_save  = std::max(FromDIP(72), avail - open_best.x - FromDIP(6));
        const int    target_w  = std::min(save_best.x, max_save);
        const wxSize next_min(target_w, save_best.y);
        if (m_saveBtn->GetMinSize() != next_min)
        {
            m_saveBtn->SetMinSize(next_min);
        }
    }

    void MainFrame::remember_book(const litrealm::book_item& book)
    {
        auto* config = wxConfigBase::Get();
        config->Write("library/selected_book_path", to_wx_string(m_library->inpx_path));
        config->Write("library/selected_book_id", static_cast<wxLongLong_t>(book.unique_id));
        config->Flush();
    }

    void MainFrame::on_list_activated(wxListEvent&)
    {
        if (m_double_click == double_click_action::open)
        {
            open_selected_book();
        }
        else
        {
            save_selected_book();
        }
    }

    void MainFrame::on_list_col_click(wxListEvent& event)
    {
        const int col = event.GetColumn();
        if (col < 0 || col > 5)
        {
            return;
        }

        const auto clicked = static_cast<sort_column>(col);
        if (m_sort_spec.column == clicked)
        {
            m_sort_spec.ascending = !m_sort_spec.ascending;
        }
        else
        {
            m_sort_spec.column    = clicked;
            m_sort_spec.ascending = (clicked != sort_column::year && clicked != sort_column::size);
        }

        m_list->SetSortIndicator(m_sort_spec);
        save_view_settings();

        if (m_loading || !m_library)
        {
            return;
        }

        if (!m_current_query.empty())
        {
            start_search();
        }
        else
        {
            set_status_message(_("Sorting..."));
            m_search_service->sort_catalog(m_library, m_sort_spec);
        }
    }

    void MainFrame::on_cover_timer(wxTimerEvent&)
    {
        request_cover();
    }

    void MainFrame::on_banner_timer(wxTimerEvent&)
    {
        m_banner->dismiss();
    }

    void MainFrame::on_cover_ready(wxThreadEvent& event)
    {
        const auto result = event.GetPayload<std::shared_ptr<cover_result>>();

        if (!result || !m_selected_book || result->generation != m_cover_service->generation())
        {
            return;
        }

        if (!result->annotation_html.empty())
        {
            const wxPoint scroll = m_details->GetViewStart();
            m_details_annotation = "<h4>" + html_escape(_("Annotation")) + "</h4>"
                                   + from_utf8(result->annotation_html) + "<hr>";
            render_details_html();
            m_details->Scroll(scroll.y > 0 ? scroll : wxPoint(0, 0));
        }

        if (!result->error.empty() || result->bytes.empty())
        {
            if (!result->error.empty())
            {
                std::println("Cover failed: {}", result->error);
            }
            m_hero->clear_cover();
            return;
        }

        m_hero->set_cover(m_selected_book->unique_id, result->bytes);
    }

    void MainFrame::on_list_right_click(wxListEvent& event)
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const long  index   = event.GetIndex() >= 0 ? event.GetIndex() : m_list->GetSelectedBookIndex();
        const auto* focused = m_list->GetBook(index);

        if (!focused)
        {
            return;
        }

        if (!m_list->IsSelected(index))
        {
            m_list->ClearSelection();
            m_list->Select(index);
            m_list->Focus(index);
        }

        const size_t selected_count = m_list->GetSelectedCount();
        const bool   has_series     = !focused->series.name.empty();
        const bool   has_author     = !focused->authors.empty();

        wxMenu menu;
        menu.Append(ID_CTX_OPEN, _("Open book"));
        menu.Enable(ID_CTX_OPEN, selected_count <= 1);

        if (selected_count > 1)
        {
            menu.Append(ID_CTX_SAVE,
                        wxString::Format(wxPLURAL("Save %s book...", "Save %s books...", static_cast<int>(selected_count)),
                                         format_count(selected_count)));
        }
        else
        {
            menu.Append(ID_CTX_SAVE, _("Save book"));
        }

        auto*      save_as_menu = new wxMenu{};
        const auto formats      = litrealm::export_formats();
        for (size_t i = 0; i < formats.size(); ++i)
        {
            const auto& info = formats[i];
            save_as_menu->Append(ID_CTX_SAVE_AS_FIRST + static_cast<int>(i),
                                 wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
        }
        menu.AppendSubMenu(save_as_menu,
                           selected_count > 1
                               ? wxString::Format(wxPLURAL("Save %s book as...", "Save %s books as...", static_cast<int>(selected_count)),
                                                  format_count(selected_count))
                               : _("Save as..."));

        menu.Append(ID_CTX_SAVE_SERIES, _("Save entire series"));
        menu.Enable(ID_CTX_SAVE_SERIES, has_series);

        menu.AppendSeparator();
        menu.Append(ID_CTX_FIND_AUTHOR, _("Show all books by author"));
        menu.Enable(ID_CTX_FIND_AUTHOR, has_author);
        menu.Append(ID_CTX_FIND_SERIES, _("Show series"));
        menu.Enable(ID_CTX_FIND_SERIES, has_series);

        menu.AppendSeparator();
        menu.Append(ID_CTX_COPY_INFO, _("Copy title and author"));
        menu.Append(ID_CTX_COPY_LIBID, _("Copy LibID"));

        menu.Bind(wxEVT_MENU, [this, library = m_library, focused](wxCommandEvent& cmd)
        {
            if (!library || library != m_library)
            {
                return;
            }

            const int id = cmd.GetId();
            if (id >= ID_CTX_SAVE_AS_FIRST && id < ID_CTX_SAVE_AS_FIRST + static_cast<int>(litrealm::export_formats().size()))
            {
                const auto format = litrealm::export_formats()[static_cast<size_t>(id - ID_CTX_SAVE_AS_FIRST)].format;
                save_selected_book(format);
                return;
            }

            switch (id)
            {
            case ID_CTX_OPEN:
                open_selected_book();
                break;
            case ID_CTX_SAVE:
                save_selected_book();
                break;
            case ID_CTX_SAVE_SERIES:
            {
                if (!m_library || focused->series.name.empty())
                {
                    break;
                }

                std::vector<const litrealm::book_item*> series_books;
                for (const auto* book : m_catalog)
                {
                    if (m_filter == book_filter_mode::active && book->is_deleted) continue;
                    if (m_filter == book_filter_mode::deleted && !book->is_deleted) continue;
                    if (book->series.name == focused->series.name)
                    {
                        series_books.push_back(book);
                    }
                }
                save_books_batch(std::move(series_books));
                break;
            }
            case ID_CTX_FIND_AUTHOR:
                if (!focused->authors.empty())
                {
                    run_operator_search("author:" + litrealm::quote_query_value(focused->authors.front().full_name()));
                }
                break;
            case ID_CTX_FIND_SERIES:
                if (!focused->series.name.empty())
                {
                    run_operator_search("series:" + litrealm::quote_query_value(focused->series.name));
                }
                break;
            case ID_CTX_COPY_INFO:
                if (wxTheClipboard->Open())
                {
                    const wxString text = format_authors(*focused, false) + " - " + from_utf8(focused->title);
                    wxTheClipboard->SetData(new wxTextDataObject{text});
                    wxTheClipboard->Close();
                }
                break;
            case ID_CTX_COPY_LIBID:
                if (wxTheClipboard->Open())
                {
                    wxTheClipboard->SetData(new wxTextDataObject{wxString::Format("%u", focused->unique_id)});
                    wxTheClipboard->Close();
                }
                break;
            }
        });

        m_list->PopupMenu(&menu);
    }

    void MainFrame::run_operator_search(const std::string& query)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        m_search_timer.Stop();
        m_toolbar->search_box()->ChangeValue(from_utf8(query));
        start_search();
    }

    void MainFrame::on_details_link_clicked(wxHtmlLinkEvent& event)
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const std::string href = event.GetLinkInfo().GetHref().ToStdString(wxConvUTF8);
        if (href.starts_with("litrealm://author/"))
        {
            run_operator_search("author:" + litrealm::quote_query_value(url_decode_utf8(std::string_view{href}.substr(18))));
        }
        else if (href.starts_with("litrealm://series/"))
        {
            run_operator_search("series:" + litrealm::quote_query_value(url_decode_utf8(std::string_view{href}.substr(18))));
        }
        else if (href.starts_with("litrealm://genre/"))
        {
            run_operator_search("genre:" + litrealm::quote_query_value(url_decode_utf8(std::string_view{href}.substr(17))));
        }
        else if (href.starts_with("litrealm://keyword/"))
        {
            const std::string kw = url_decode_utf8(std::string_view{href}.substr(19));
            run_operator_search(litrealm::quote_query_value(kw));
        }
    }

    void MainFrame::on_hero_link_clicked(wxCommandEvent& event)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        const std::string action = event.GetString().ToStdString(wxConvUTF8);
        if (action.starts_with("author:"))
        {
            run_operator_search("author:" + litrealm::quote_query_value(std::string_view{action}.substr(7)));
        }
        else if (action.starts_with("series:"))
        {
            run_operator_search("series:" + litrealm::quote_query_value(std::string_view{action}.substr(7)));
        }
        else if (action.starts_with("genre:"))
        {
            run_operator_search("genre:" + litrealm::quote_query_value(std::string_view{action}.substr(6)));
        }
    }

    void MainFrame::on_save_dropdown(wxCommandEvent&)
    {
        if (!m_library || m_loading)
        {
            return;
        }

        wxMenu     menu;
        const auto formats = litrealm::export_formats();
        for (size_t i = 0; i < formats.size(); ++i)
        {
            const auto& info = formats[i];
            menu.Append(ID_CTX_SAVE_AS_FIRST + static_cast<int>(i),
                        wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
        }
        menu.Bind(wxEVT_MENU, [this](wxCommandEvent& cmd)
        {
            const int  idx     = cmd.GetId() - ID_CTX_SAVE_AS_FIRST;
            const auto formats = litrealm::export_formats();
            if (idx >= 0 && static_cast<size_t>(idx) < formats.size())
            {
                save_selected_book(formats[static_cast<size_t>(idx)].format);
            }
        });

        const wxRect r = m_saveBtn->dropdown_screen_rect();
        PopupMenu(&menu, ScreenToClient(wxPoint(r.GetLeft(), r.GetBottom())));
    }

    void MainFrame::on_status_format_click(wxCommandEvent&)
    {
        wxMenu     menu;
        const auto current = configured_export_format();
        const auto formats = litrealm::export_formats();
        for (size_t i = 0; i < formats.size(); ++i)
        {
            const auto& info = formats[i];
            auto*       item = menu.AppendRadioItem(ID_CTX_SAVE_AS_FIRST + static_cast<int>(i),
                                                    wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
            if (info.format == current)
            {
                item->Check(true);
            }
        }
        menu.Bind(wxEVT_MENU, [this](wxCommandEvent& cmd)
        {
            const int  idx     = cmd.GetId() - ID_CTX_SAVE_AS_FIRST;
            const auto formats = litrealm::export_formats();
            if (idx >= 0 && static_cast<size_t>(idx) < formats.size())
            {
                auto* config = wxConfigBase::Get();
                config->Write("export/format", from_utf8(litrealm::export_format_key(formats[static_cast<size_t>(idx)].format)));
                config->Flush();
                update_action_states();
            }
        });

        const wxRect r = m_statusBar->format_badge_screen_rect();
        PopupMenu(&menu, ScreenToClient(wxPoint(r.GetLeft(), r.GetTop())));
    }

    std::filesystem::path MainFrame::request_output_dir()
    {
        wxConfigBase* config = wxConfigBase::Get();
        wxString      directory;
        config->Read("library/output_dir", &directory);

        if (!directory.empty())
        {
            const auto      path = to_fs_path(directory);
            std::error_code ec;
            if (std::filesystem::is_directory(path, ec))
            {
                return path;
            }
        }

        wxDirDialog dialog{this, _("Select output folder"), directory, wxDD_DEFAULT_STYLE};
        if (dialog.ShowModal() != wxID_OK)
        {
            return {};
        }

        directory = dialog.GetPath();
        config->Write("library/output_dir", directory);
        config->Flush();
        return to_fs_path(directory);
    }

    litrealm::export_format MainFrame::configured_export_format() const
    {
        wxConfigBase* config = wxConfigBase::Get();
        wxString      format_key;
        config->Read("export/format", &format_key, "original");
        return litrealm::parse_export_format(format_key.ToStdString(wxConvUTF8));
    }

    void MainFrame::save_selected_book(const std::optional<litrealm::export_format> format_override)
    {
        if (!m_library)
        {
            return;
        }

        auto books = m_list->GetSelectedBooks();
        if (books.empty() && m_selected_book)
        {
            books.push_back(m_selected_book);
        }

        save_books_batch(std::move(books), format_override);
    }

    void MainFrame::save_books_batch(std::vector<const litrealm::book_item*>    books,
                                     const std::optional<litrealm::export_format> format_override)
    {
        if (!m_library || books.empty())
        {
            return;
        }

        const auto library = m_library;

        if (books.size() > batch_export_confirm_threshold)
        {
            const int answer = wxMessageBox(
                wxString::Format(wxPLURAL("Export %s book to the output folder?",
                                          "Export %s books to the output folder?",
                                          static_cast<int>(books.size())),
                                 format_count(books.size())),
                _("Save books"),
                wxYES_NO | wxICON_QUESTION,
                this);

            if (answer != wxYES)
            {
                return;
            }
        }

        const auto output_dir = request_output_dir();
        if (output_dir.empty())
        {
            return;
        }

        wxConfigBase* config = wxConfigBase::Get();
        wxString      filename_template;
        config->Read("export/filename_template", &filename_template, from_utf8(litrealm::default_filename_template));

        const auto format = format_override.value_or(configured_export_format());

        set_status_message(books.size() == 1
                               ? _("Saving book...")
                               : wxString::Format(_("Exporting 0/%s..."), format_count(books.size())));

        m_export_service->export_books(library, std::move(books), output_dir, filename_template.ToStdString(wxConvUTF8), format);
    }

    void MainFrame::open_selected_book()
    {
        if (!m_library || !m_selected_book)
        {
            return;
        }
        set_status_message(_("Opening book..."));
        m_export_service->open_book(m_library, *m_selected_book, user_cache_root() / "open");
    }

    void MainFrame::on_export_progress(wxThreadEvent& event)
    {
        const auto progress = event.GetPayload<std::shared_ptr<export_progress>>();
        if (!progress)
        {
            return;
        }
        set_status_message(wxString::Format(_("Exporting %s/%s..."), format_count(progress->done), format_count(progress->total)));
    }

    void MainFrame::on_export_done(wxThreadEvent& event)
    {
        const auto result = event.GetPayload<std::shared_ptr<export_result>>();
        if (!result)
        {
            return;
        }

        if (result->open_in_reader)
        {
            if (result->succeeded > 0 && !result->last_path.empty())
            {
                if (wxLaunchDefaultApplication(to_wx_string(result->last_path)))
                {
                    set_status_message(_("Opened:") + " " + to_wx_string(result->last_path.filename()));
                }
                else
                {
                    wxMessageBox(_("Could not launch the system application for this file."),
                                 _("Open book"),
                                 wxOK | wxICON_ERROR,
                                 this);
                    set_status_message(_("Open failed"));
                }
            }
            else
            {
                std::println("Open book failed: {}", result->first_error);
                wxMessageBox(from_utf8(result->first_error), _("Open book"), wxOK | wxICON_ERROR, this);
                set_status_message(_("Open failed"));
            }
            return;
        }

        auto append_file_list = [](wxString& out, const std::vector<std::filesystem::path>& files)
        {
            constexpr size_t max_listed = 10;
            const size_t     shown      = std::min(files.size(), max_listed);

            for (size_t i = 0; i < shown; ++i)
            {
                out += "\n- " + to_wx_string(files[i].filename());
            }

            if (files.size() > max_listed)
            {
                out += "\n" + wxString::Format(_("... and %s more"), format_count(files.size() - max_listed));
            }
        };

#ifdef __WXGTK__
        constexpr const char* blank_line = "\n \n";
#else
        constexpr const char* blank_line = "\n\n";
#endif

        const wxString folder = to_wx_string(result->output_dir);

        if (result->failed == 0 && result->skipped == 0)
        {
            if (result->succeeded == 1)
            {
                // Non-blocking TactileBanner for single-book success (with Open folder + dismiss).
                const wxString fname = to_wx_string(result->last_path.filename());
                set_status_message(_("Saved:") + " " + fname);
                m_banner->show_message(wxString::Format(_("Saved: %s"), fname), result->output_dir);
                m_banner_timer.StartOnce(6000);
            }
            else
            {
                set_status_message(wxString::Format(wxPLURAL("Saved %s book", "Saved %s books", static_cast<int>(result->succeeded)),
                                                    format_count(result->succeeded)));
                wxString message = wxString::Format(wxPLURAL("Saved %s book to:\n%s", "Saved %s books to:\n%s", static_cast<int>(result->succeeded)),
                                                    format_count(result->succeeded),
                                                    folder);
                append_file_list(message, result->saved_files);
                if (show_export_summary_dialog(this, message, _("Save books"), wxICON_INFORMATION))
                {
                    open_folder_path(result->output_dir);
                }
            }
            return;
        }

        if (result->failed == 0)
        {
            wxString message = wxString::Format(_("Output folder:\n%s"), folder);

            if (!result->saved_files.empty())
            {
                message += blank_line + wxString::Format(_("Saved (%s):"), format_count(result->saved_files.size()));
                append_file_list(message, result->saved_files);
            }

            if (!result->skipped_files.empty())
            {
                message += blank_line
                           + wxString::Format(wxPLURAL("Skipped (already exists, %s):",
                                                       "Skipped (already exist, %s):",
                                                       static_cast<int>(result->skipped_files.size())),
                                              format_count(result->skipped_files.size()));
                append_file_list(message, result->skipped_files);
            }

            if (result->succeeded == 0)
            {
                set_status_message(wxString::Format(wxPLURAL("Skipped %s existing file",
                                                             "Skipped %s existing files",
                                                             static_cast<int>(result->skipped)),
                                                    format_count(result->skipped)));
            }
            else
            {
                set_status_message(wxString::Format(_("Saved %s, skipped %s"),
                                                    format_count(result->succeeded),
                                                    format_count(result->skipped)));
            }

            const wxString title = (result->succeeded + result->skipped) == 1 ? _("Save book") : _("Save books");
            if (show_export_summary_dialog(this, message, title, wxICON_WARNING))
            {
                open_folder_path(result->output_dir);
            }
            return;
        }

        std::println("Export failed ({} succeeded, {} skipped, {} failed): {}",
                     result->succeeded,
                     result->skipped,
                     result->failed,
                     result->first_error);

        if (result->succeeded == 0 && result->skipped == 0)
        {
            const wxString title   = result->failed == 1 ? _("Save book") : _("Save books");
            const wxString message = result->failed == 1
                                         ? from_utf8(result->first_error)
                                         : wxString::Format(_("Failed: %s\nFirst error: %s"),
                                                            format_count(result->failed),
                                                            from_utf8(result->first_error));
            show_message_with_icon(this, message, title, wxOK | wxICON_ERROR);
            set_status_message(_("Export failed"));
        }
        else
        {
            wxString message = wxString::Format(_("Output folder:\n%s"), folder);
            message += blank_line
                       + wxString::Format(_("Failed: %s\nFirst error: %s"),
                                          format_count(result->failed),
                                          from_utf8(result->first_error));

            if (!result->saved_files.empty())
            {
                message += blank_line + wxString::Format(_("Saved (%s):"), format_count(result->saved_files.size()));
                append_file_list(message, result->saved_files);
            }

            if (!result->skipped_files.empty())
            {
                message += blank_line
                           + wxString::Format(wxPLURAL("Skipped (already exists, %s):",
                                                       "Skipped (already exist, %s):",
                                                       static_cast<int>(result->skipped_files.size())),
                                              format_count(result->skipped_files.size()));
                append_file_list(message, result->skipped_files);
            }

            if (show_export_summary_dialog(this, message, _("Save books"), wxICON_WARNING))
            {
                open_folder_path(result->output_dir);
            }
            set_status_message(wxString::Format(_("Saved %s, skipped %s, failed %s"),
                                                format_count(result->succeeded),
                                                format_count(result->skipped),
                                                format_count(result->failed)));
        }
    }

    void MainFrame::on_filter_selected(const book_filter_mode mode)
    {
        if (m_filter == mode)
        {
            sync_filter_ui();
            return;
        }
        m_filter = mode;
        sync_filter_ui();
        save_view_settings();
        if (m_library)
        {
            apply_filter();
        }
    }

    void MainFrame::on_reset_columns(wxCommandEvent&)
    {
        m_list->reset_column_shares();
    }

    void MainFrame::on_search_help(wxCommandEvent&)
    {
        show_search_syntax_dialog(this, m_palette);
    }

    void MainFrame::on_settings(wxCommandEvent&)
    {
        wxConfigBase* config = wxConfigBase::Get();

        settings_values current;
        config->Read("library/inpx_path", &current.inpx_path);
        config->Read("library/output_dir", &current.output_dir);
        config->Read("ui/language", &current.language);
        config->Read("export/filename_template", &current.filename_template, from_utf8(litrealm::default_filename_template));
        current.export_format = configured_export_format();
        current.theme         = m_theme_mode;
        current.double_click  = m_double_click;

        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        const auto       i18n_dir = to_fs_path(executable.GetPath()) / "assets" / "i18n";

        SettingsDialog dialog{this, current, m_selected_book, i18n_dir};
        if (dialog.ShowModal() != wxID_OK)
        {
            return;
        }

        const auto values           = dialog.values();
        const bool language_changed =
            canonical_language_code(values.language.ToStdString(wxConvUTF8)) !=
            canonical_language_code(current.language.ToStdString(wxConvUTF8));
        const bool inpx_changed     = values.inpx_path != current.inpx_path;
        const bool theme_changed    = values.theme != current.theme;

        if (inpx_changed)
        {
            config->Write("library/inpx_path", values.inpx_path);
        }

        config->Write("library/output_dir", values.output_dir);
        config->Write("ui/language", values.language);
        config->Write("ui/theme", from_utf8(theme_mode_key(values.theme)));
        config->Write("ui/double_click_action", from_utf8(double_click_action_key(values.double_click)));
        config->Write("export/filename_template", values.filename_template);
        config->Write("export/format", from_utf8(litrealm::export_format_key(values.export_format)));
        config->Flush();

        m_theme_mode   = values.theme;
        m_double_click = values.double_click;

        if (theme_changed)
        {
            apply_app_appearance(m_theme_mode);
            CallAfter([this] { apply_theme(); });
        }

        update_action_states();

        if (language_changed)
        {
            wxMessageBox(_("The language change takes effect after restart."), _("Settings"), wxOK | wxICON_INFORMATION, this);
        }

        std::error_code inpx_ec;
        const bool      can_open_saved =
            !m_library && !m_loading && !values.inpx_path.empty()
            && std::filesystem::is_regular_file(to_fs_path(values.inpx_path), inpx_ec);

        if (inpx_changed || can_open_saved)
        {
            request_library(to_fs_path(values.inpx_path));
        }
    }

    void MainFrame::on_save_book(wxCommandEvent&)
    {
        save_selected_book();
    }

    void MainFrame::on_open_book(wxCommandEvent&)
    {
        open_selected_book();
    }

    void MainFrame::on_open_output_folder(wxCommandEvent&)
    {
        open_output_folder();
    }

    void MainFrame::on_clear_recent(wxCommandEvent&)
    {
        m_recent_libraries.clear();
        auto* config = wxConfigBase::Get();
        for (size_t i = 0; i < max_recent_libraries; ++i)
        {
            config->DeleteEntry(wxString::Format("library/recent_%zu", i));
        }
        config->Flush();
        rebuild_recent_menu();
    }

    void MainFrame::on_about(wxCommandEvent&)
    {
        show_about_dialog(this);
    }

    void MainFrame::on_exit(wxCommandEvent&)
    {
        Close(true);
    }

    void MainFrame::clear_search_history()
    {
        m_search_history.clear();
        m_search_history_index = 0;
        update_action_states();
    }

    void MainFrame::record_search_history(const std::string& query)
    {
        if (query.empty())
        {
            return;
        }

        if (m_search_history_index < m_search_history.size())
        {
            m_search_history.resize(m_search_history_index);
        }

        if (!m_search_history.empty() && m_search_history.back() == query)
        {
            m_search_history_index = m_search_history.size();
            update_action_states();
            return;
        }

        if (m_search_history.size() >= max_search_history)
        {
            m_search_history.erase(m_search_history.begin());
        }

        m_search_history.push_back(query);
        m_search_history_index = m_search_history.size();
        update_action_states();
    }

    void MainFrame::navigate_search_history(const int delta)
    {
        if (m_loading || !m_library || m_search_history.empty())
        {
            return;
        }

        const int target = static_cast<int>(m_search_history_index) - 1 + delta;
        if (target < 0 || target >= static_cast<int>(m_search_history.size()))
        {
            return;
        }

        m_search_history_index = static_cast<size_t>(target) + 1;
        m_navigating_history   = true;
        m_search_timer.Stop();
        m_toolbar->search_box()->ChangeValue(from_utf8(m_search_history[static_cast<size_t>(target)]));
        start_search();
        m_navigating_history = false;
        update_action_states();
    }

    void MainFrame::open_folder_path(const std::filesystem::path& folder)
    {
        if (folder.empty())
        {
            wxMessageBox(_("No output folder is configured yet."), _("Open output folder"), wxOK | wxICON_INFORMATION, this);
            return;
        }

        std::error_code ec;
        if (!std::filesystem::is_directory(folder, ec))
        {
            wxMessageBox(_("The configured output folder does not exist."), _("Open output folder"), wxOK | wxICON_ERROR, this);
            return;
        }

        wxLaunchDefaultApplication(to_wx_string(folder));
    }

    void MainFrame::open_output_folder()
    {
        wxString directory;
        wxConfigBase::Get()->Read("library/output_dir", &directory);
        open_folder_path(directory.empty() ? std::filesystem::path{} : to_fs_path(directory));
    }

    void MainFrame::on_char_hook(wxKeyEvent& event)
    {
        const int   key   = event.GetKeyCode();
        const bool  ctrl  = event.ControlDown();
        const bool  alt   = event.AltDown();
        const bool  shift = event.ShiftDown();
        const auto* focus = wxWindow::FindFocus();
        auto*       search = m_toolbar->search_box();

        // Ctrl+F: focus search box and select text.
        if (ctrl && !alt && !shift && (key == 'F' || key == 'f'))
        {
            if (search->IsEnabled())
            {
                search->SetFocus();
                search->SelectAll();
            }
            return;
        }

        // '/': focus search box when the book list has focus.
        if (!ctrl && !alt && !shift && key == '/' && is_descendant_or_self(focus, m_list))
        {
            if (search->IsEnabled())
            {
                search->SetFocus();
                search->SelectAll();
            }
            return;
        }

        // Esc in search box: clear search if non-empty, else move focus to list.
        if (!ctrl && !alt && !shift && key == WXK_ESCAPE && is_descendant_or_self(focus, search))
        {
            if (!search->IsEmpty())
            {
                m_search_timer.Stop();
                m_search_service->cancel();
                search->ChangeValue(wxEmptyString);
                m_current_query.clear();
                apply_filter();
            }
            else if (m_list->IsEnabled())
            {
                m_list->SetFocus();
            }
            return;
        }

        // Down arrow in search box: jump directly to book list.
        if (!ctrl && !alt && !shift && key == WXK_DOWN && is_descendant_or_self(focus, search))
        {
            if (m_list->IsEnabled())
            {
                m_list->SetFocus();
                if (m_list->GetSelectedCount() == 0 && m_list->GetItemCount() > 0)
                {
                    m_list->Select(0);
                    m_list->Focus(0);
                }
            }
            return;
        }

        event.Skip();
    }

    void MainFrame::load_recent_libraries()
    {
        m_recent_libraries.clear();
        wxConfigBase* config = wxConfigBase::Get();

        for (size_t i = 0; i < max_recent_libraries; ++i)
        {
            wxString entry;
            if (config->Read(wxString::Format("library/recent_%zu", i), &entry) && !entry.empty())
            {
                m_recent_libraries.push_back(to_fs_path(entry));
            }
        }

        rebuild_recent_menu();
    }

    void MainFrame::add_recent_library(const std::filesystem::path& path)
    {
        if (path.empty())
        {
            return;
        }

        const wxString new_str = to_wx_string(path);
        std::erase_if(m_recent_libraries, [&new_str, &path](const std::filesystem::path& existing)
        {
            return same_library(new_str, existing) || existing == path;
        });

        m_recent_libraries.insert(m_recent_libraries.begin(), path);
        if (m_recent_libraries.size() > max_recent_libraries)
        {
            m_recent_libraries.resize(max_recent_libraries);
        }

        wxConfigBase* config = wxConfigBase::Get();
        for (size_t i = 0; i < max_recent_libraries; ++i)
        {
            const wxString key = wxString::Format("library/recent_%zu", i);
            if (i < m_recent_libraries.size())
            {
                config->Write(key, to_wx_string(m_recent_libraries[i]));
            }
            else
            {
                config->DeleteEntry(key);
            }
        }
        config->Flush();

        rebuild_recent_menu();
    }

    void MainFrame::rebuild_recent_menu()
    {
        if (!m_recent_menu)
        {
            return;
        }

        while (m_recent_menu->GetMenuItemCount() > 0)
        {
            m_recent_menu->Destroy(m_recent_menu->FindItemByPosition(0));
        }

        if (m_recent_libraries.empty())
        {
            auto* empty = m_recent_menu->Append(wxID_ANY, _("(Empty)"));
            empty->Enable(false);
            return;
        }

        for (size_t i = 0; i < m_recent_libraries.size(); ++i)
        {
            const wxString label = wxString::Format("%zu. %s",
                                                    i + 1,
                                                    escape_menu_label(from_utf8(format_recent_library_label(m_recent_libraries[i]))));
            m_recent_menu->Append(ID_RECENT_FIRST + static_cast<int>(i), label);
        }

        m_recent_menu->AppendSeparator();
        m_recent_menu->Append(ID_CLEAR_RECENT, _("Clear recent"));
    }

    void MainFrame::on_recent_library(wxCommandEvent& event)
    {
        const int idx = event.GetId() - ID_RECENT_FIRST;
        if (idx < 0 || static_cast<size_t>(idx) >= m_recent_libraries.size())
        {
            return;
        }
        request_library(m_recent_libraries[static_cast<size_t>(idx)]);
    }
}
