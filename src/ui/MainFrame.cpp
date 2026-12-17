#include "pch.hpp"

#include "ui/MainFrame.hpp"

#include "ui/BookListCtrl.hpp"
#include "ui/BookSort.hpp"
#include "ui/CoverService.hpp"
#include "ui/ExportService.hpp"
#include "ui/Format.hpp"
#include "ui/SearchService.hpp"
#include "ui/SettingsDialog.hpp"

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
#endif
#include <wx/settings.h>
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
        // the standard theme icon via wxArtProvider::GetMessageBoxIcon().
        wxGenericMessageDialog dialog{parent, message, caption, style};
        dialog.ShowModal();
#else
        wxMessageBox(message, caption, style, parent);
#endif
    }
}

namespace ui
{
    MainFrame::MainFrame() : MainFrameBase{nullptr}
    {
        m_splitter->Disconnect(wxEVT_IDLE, wxIdleEventHandler(MainFrameBase::m_splitterOnIdle), nullptr, this);

        wxPersistentRegisterAndRestore(this, "MainFrame");
        wxPersistentRegisterAndRestore(m_splitter, "MainSplitter");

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

        // wxFormBuilder generates the toolbar tools with empty help strings, so they get no tooltips.
        m_toolBar->SetToolShortHelp(wxID_OPEN, _("Open an INPX library"));
        m_toolBar->SetToolShortHelp(wxID_SAVE, _("Save the selected book"));
        m_toolBar->SetToolShortHelp(ID_SETTINGS, _("Change the library, output folder and language settings"));
        m_toolBar->SetToolShortHelp(ID_SHOW_DELETED, _("Show deleted books"));

        m_list = new BookListCtrl(m_listPanel);
        auto* list_sizer = new wxBoxSizer(wxVERTICAL);
        list_sizer->Add(m_list, 1, wxEXPAND);
        m_listPanel->SetSizer(list_sizer);

        m_coverPanel->SetMinSize(wxSize(220, 300));

        m_cover = new wxStaticBitmap(m_coverPanel, wxID_ANY, wxNullBitmap);
        auto* cover_sizer = new wxBoxSizer(wxVERTICAL);
        cover_sizer->Add(m_cover, 1, wxALIGN_CENTER | wxALL, 5);
        m_coverPanel->SetSizer(cover_sizer);
        m_cover->Hide();

        m_details->SetBorders(12);
        m_details->SetCanFocus(false);

        m_search_timer.SetOwner(this, ID_SEARCH_TIMER);
        m_load_timer.SetOwner(this, ID_LOAD_TIMER);
        m_cover_timer.SetOwner(this, ID_COVER_TIMER);

        m_search_service = std::make_unique<SearchService>(this);
        m_cover_service  = std::make_unique<CoverService>(this);
        m_export_service = std::make_unique<ExportService>(this);

        wxConfigBase* config = wxConfigBase::Get();

        long show_deleted = 0;
        config->Read("view/show_deleted", &show_deleted, 0);
        m_show_deleted = show_deleted != 0;

        wxString filter;
        config->Read("view/book_filter", &filter, "active");

        if (filter == "all")
        {
            m_filter = filter_mode::all;
        }
        else if (filter == "deleted")
        {
            m_filter = filter_mode::deleted;
        }
        else
        {
            m_filter = filter_mode::active;
        }

        if (!m_show_deleted)
        {
            m_filter = filter_mode::active;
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

        m_recent_menu = new wxMenu();
        m_fileMenu->Insert(1, wxID_ANY, _("Recent libraries"), m_recent_menu);
        load_recent_libraries();

        m_searchCtrl->Enable(false);
        m_list->Enable(false);
        set_save_enabled(false);

        Bind(wxEVT_MENU, &MainFrame::on_open_library, this, wxID_OPEN);
        Bind(wxEVT_MENU, &MainFrame::on_settings, this, ID_SETTINGS);
        Bind(wxEVT_MENU, &MainFrame::on_save_book, this, wxID_SAVE);
        Bind(wxEVT_BUTTON, &MainFrame::on_save_book, this, ID_SAVE_BOOK);
        Bind(wxEVT_MENU, &MainFrame::on_show_deleted, this, ID_SHOW_DELETED);

        Bind(wxEVT_MENU, &MainFrame::on_filter_active, this, ID_FILTER_ACTIVE);
        Bind(wxEVT_MENU, &MainFrame::on_filter_all, this, ID_FILTER_ALL);
        Bind(wxEVT_MENU, &MainFrame::on_filter_deleted, this, ID_FILTER_DELETED);

        Bind(wxEVT_MENU, &MainFrame::on_about, this, wxID_ABOUT);
        Bind(wxEVT_MENU, &MainFrame::on_exit, this, wxID_EXIT);

        Bind(wxEVT_TEXT, &MainFrame::on_search_text, this, m_searchCtrl->GetId());
        Bind(wxEVT_TEXT_ENTER, &MainFrame::on_search_enter, this, m_searchCtrl->GetId());
        Bind(wxEVT_SEARCHCTRL_CANCEL_BTN, &MainFrame::on_search_cancel, this, m_searchCtrl->GetId());
        Bind(wxEVT_TIMER, &MainFrame::on_search_timer, this, ID_SEARCH_TIMER);
        Bind(wxEVT_TIMER, &MainFrame::on_load_timer, this, ID_LOAD_TIMER);
        Bind(wxEVT_TIMER, &MainFrame::on_cover_timer, this, ID_COVER_TIMER);
        Bind(EVT_SEARCH_RESULTS, &MainFrame::on_search_results, this);
        Bind(EVT_LIBRARY_LOADED, &MainFrame::on_library_loaded, this);
        Bind(EVT_COVER_READY, &MainFrame::on_cover_ready, this);
        Bind(EVT_EXPORT_PROGRESS, &MainFrame::on_export_progress, this);
        Bind(EVT_EXPORT_DONE, &MainFrame::on_export_done, this);
        Bind(wxEVT_SYS_COLOUR_CHANGED, &MainFrame::on_system_colour_changed, this);
        Bind(wxEVT_CHAR_HOOK, &MainFrame::on_char_hook, this);
        Bind(wxEVT_MENU,
             &MainFrame::on_recent_library,
             this,
             ID_RECENT_FIRST,
             ID_RECENT_FIRST + static_cast<int>(max_recent_libraries) - 1);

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
            // Clicking an already selected fallback need not produce a selection event.
            const long selected = m_list->GetSelectedBookIndex();
            int flags = 0;

            if (selected >= 0 && !m_loading && m_library && !event.HasModifiers() &&
                m_list->HitTest(event.GetPosition(), flags) == selected)
            {
                if (const auto* book = m_list->GetBook(selected))
                {
                    remember_book(*book);
                }
            }

            event.Skip();
        });

        set_show_deleted_ui();
        set_placeholder();
    }

    MainFrame::~MainFrame()
    {
        // The list keeps raw pointers into the collection, which is released before the child windows;
        // drop them first so a late paint can not dereference freed books.
        m_list->SetBooks({});

        // The library load can take seconds, so ask it to stop before waiting for the thread.
        m_load_progress.cancel.store(true, std::memory_order_relaxed);
        m_cache_write_cancel.store(true, std::memory_order_relaxed);

        m_search_timer.Stop();
        m_load_timer.Stop();
        m_cover_timer.Stop();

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

        const auto path = to_fs_path(last_path);

        std::error_code ec;

        if (std::filesystem::exists(path, ec))
        {
            request_library(path);
        }
    }

    MainFrame::filter_mode MainFrame::effective_filter() const
    {
        return m_show_deleted ? m_filter : filter_mode::active;
    }

    void MainFrame::set_show_deleted_ui()
    {
        if (auto* item = m_viewMenu->FindItem(ID_SHOW_DELETED))
        {
            item->Check(m_show_deleted);
        }

        m_toolBar->ToggleTool(ID_SHOW_DELETED, m_show_deleted);

        if (auto* item = m_viewMenu->FindItem(ID_FILTER_ACTIVE))
        {
            item->Check(!m_show_deleted || m_filter == filter_mode::active);
            item->Enable(true);
        }

        if (auto* item = m_viewMenu->FindItem(ID_FILTER_ALL))
        {
            item->Enable(m_show_deleted);
            item->Check(m_show_deleted && m_filter == filter_mode::all);
        }

        if (auto* item = m_viewMenu->FindItem(ID_FILTER_DELETED))
        {
            item->Enable(m_show_deleted);
            item->Check(m_show_deleted && m_filter == filter_mode::deleted);
        }
    }

    void MainFrame::save_view_settings()
    {
        wxString filter_name = "active";

        switch (m_filter)
        {
        case filter_mode::all:
            filter_name = "all";
            break;
        case filter_mode::deleted:
            filter_name = "deleted";
            break;
        case filter_mode::active:
            break;
        }

        wxConfigBase* config = wxConfigBase::Get();
        config->Write("view/show_deleted", static_cast<long>(m_show_deleted));
        config->Write("view/book_filter", filter_name);
        config->Write("view/sort_column", static_cast<long>(m_sort_spec.column));
        config->Write("view/sort_ascending", static_cast<long>(m_sort_spec.ascending));
        config->Flush();
    }

    void MainFrame::set_placeholder()
    {
        m_selected_book = nullptr;
        m_cover_timer.Stop();
        m_searchCtrl->ChangeValue(wxEmptyString);
        SetTitle("LitRealm");

        if (m_cover_service)
        {
            m_cover_service->cancel();
        }

        m_cover->Hide();
        m_coverPanel->Layout();
        set_save_enabled(false);
        m_list->SetBooks({});
        m_list->Enable(false);
        m_searchCtrl->Enable(false);

        set_result_label(_("Open a library to start"));

        set_details_html("<h2>" + html_escape(_("LitRealm")) + "</h2><p>" +
                         html_escape(_("Open an INPX library to browse and search books.")) + "</p>");

        set_status_message(_("Open a library to start"));
        set_right_status(_("No library loaded"));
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

        m_searchCtrl->Enable(false);
        m_list->Enable(false);
        set_save_enabled(false);
        m_toolBar->EnableTool(wxID_OPEN, false);

        if (auto* item = m_fileMenu->FindItem(wxID_OPEN))
        {
            item->Enable(false);
        }

        set_status_message(_("Loading library..."));
        set_right_status(to_wx_string(path.filename()));
        m_load_timer.Start(100);

        auto absolute_path = std::filesystem::absolute(path, ec);

        try
        {
            const sort_spec       load_sort  = m_sort_spec;
            const auto            final_path = ec ? path : std::move(absolute_path);
            const auto            cache_path = litrealm::index_cache_path(final_path, user_cache_root() / "cache");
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
            // A thread that can not start leaves the frame in the loading state, so restore it here.
            std::println("Can not start the library load thread: {}", e.what());

            m_loading = false;
            m_load_timer.Stop();
            m_toolBar->EnableTool(wxID_OPEN, true);

            if (auto* item = m_fileMenu->FindItem(wxID_OPEN))
            {
                item->Enable(true);
            }

            if (m_library)
            {
                m_searchCtrl->Enable(true);
                m_list->Enable(true);
                set_status_message(_("Library loaded"));
                update_library_status();
                apply_filter();
            }
            else
            {
                set_placeholder();
            }

            wxMessageBox(from_utf8(e.what()), _("Library load failed"), wxOK | wxICON_ERROR, this);
        }
    }

    void MainFrame::request_library(const std::filesystem::path& path)
    {
        if (m_loading || m_load_thread.joinable())
        {
            // Cancel the running load so the pending request takes effect promptly.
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

        // Drop raw book pointers from the list before releasing the collection, and clear m_library /
        // m_catalog before set_placeholder() so update_status_left() shows no stale book count.
        m_list->SetBooks({});
        m_library.reset();
        m_catalog.clear();
        m_current_query.clear();
        set_placeholder();

        // A load that finishes after the request would write its own path; keep the cleared state.
        wxConfigBase* config = wxConfigBase::Get();
        config->Write("library/inpx_path", wxString{});
        config->Flush();
    }

    void MainFrame::set_status_message(const wxString& text)
    {
        m_status_message = text;
        update_status_left();
    }

    void MainFrame::set_right_status(const wxString& text)
    {
        const int text_width = m_statusBar->GetTextExtent(text).GetWidth();
        const int min_width  = m_statusBar->FromDIP(80);
        const int padding    = m_statusBar->FromDIP(40); // margins + wxSTB_SIZEGRIP
        int       width      = std::max(min_width, text_width + padding);

        const int bar_width = m_statusBar->GetClientSize().x;
        if (bar_width > 0)
        {
            width = std::min(width, std::max(min_width, bar_width / 2));
        }

        const int widths[] = {-1, width};
        m_statusBar->SetStatusWidths(2, widths);
        SetStatusText(text, 1);
    }

    void MainFrame::update_status_left()
    {
        if (!m_library || m_loading)
        {
            SetStatusText(m_status_message, 0);
            return;
        }

        const size_t shown = m_list ? static_cast<size_t>(std::max(0, m_list->GetItemCount())) : 0;
        const size_t total = m_catalog.size();

        wxString left = wxString::Format(wxPLURAL("%s of %s book selected", "%s of %s books selected", static_cast<int>(total)),
                                         format_count(shown),
                                         format_count(total));

        if (!m_status_message.empty())
        {
            left += " | " + m_status_message;
        }

        SetStatusText(left, 0);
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
            // A failed worker or a bad line leaves the library incomplete; the count is the number of
            // failed entries, not of books, because the books of a failed file are unknown.
            const auto skipped = m_library->failed_items.size();
            status += " | " +
                      wxString::Format(wxPLURAL("%s item skipped", "%s items skipped", static_cast<int>(skipped)),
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
            set_status_message(_("Preparing catalog..."));
        }
        else
        {
            set_status_message(wxString::Format(wxPLURAL("Loading %s/%s, %s book", "Loading %s/%s, %s books", static_cast<int>(books)),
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

        m_toolBar->EnableTool(wxID_OPEN, true);

        if (auto* item = m_fileMenu->FindItem(wxID_OPEN))
        {
            item->Enable(true);
        }

        const auto result = event.GetPayload<std::shared_ptr<load_result>>();

        if (!result)
        {
            apply_pending_library();
            return;
        }

        if (!result->error.empty())
        {
            if (result->error == litrealm::load_cancelled && m_pending_library_path)
            {
                apply_pending_library();
                return;
            }

            std::println("Library load failed: {}", result->error);
            wxMessageBox(from_utf8(result->error), _("Library load failed"), wxOK | wxICON_ERROR, this);
            set_status_message(_("Library load failed"));

            if (m_library)
            {
                m_searchCtrl->Enable(true);
                m_list->Enable(true);
                update_library_status();
                apply_filter();
            }
            else
            {
                set_placeholder();
            }

            apply_pending_library();
            return;
        }

        m_search_timer.Stop();
        clear_details();

        // Cancel the search and empty the list before the collection they point into is released.
        m_search_service->cancel();
        if (m_cover_service)
        {
            m_cover_service->clear_cache();
        }
        m_list->SetBooks({});

        m_library           = result->collection;
        m_catalog           = std::move(result->catalog);
        m_catalog_sort_spec = result->sort;

        std::println("Loaded {} books", m_catalog.size());

        m_searchCtrl->ChangeValue(wxEmptyString);
        m_current_query.clear();
        m_searchCtrl->Enable(true);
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
            // Cancel and join any previous cache write before starting a new one.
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
        m_searchCtrl->SetFocus();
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
        // Invalidate results of a running search: they belong to the query being dropped.
        m_search_service->cancel();
        m_searchCtrl->ChangeValue(wxEmptyString);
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
        update_status_left();
        set_result_label(_("Type at least 3 characters in each word"));

        set_details_html("<p>" + html_escape(_("Type at least 3 characters in each word to search.")) + "</p>");
    }

    void MainFrame::start_search()
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const std::string           query  = m_searchCtrl->GetValue().ToStdString(wxConvUTF8);
        const litrealm::search_query parsed = litrealm::parse_search_query(query);

        // Any start_search() invalidates the request that is still in flight: it either replaces it
        // below or leaves the UI without a search result to wait for.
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
        set_result_label(_("Searching..."));

        litrealm::books_filter filter = litrealm::books_filter::active;

        switch (effective_filter())
        {
        case filter_mode::all:
            filter = litrealm::books_filter::all;
            break;
        case filter_mode::deleted:
            filter = litrealm::books_filter::deleted;
            break;
        case filter_mode::active:
            break;
        }

        m_search_service->search(m_library, query, {.filter = filter}, m_sort_spec);
    }

    void MainFrame::on_search_results(wxThreadEvent& event)
    {
        const auto result = event.GetPayload<std::shared_ptr<search_result>>();

        // Results of a superseded search may still be queued; their books can outlive a replaced library.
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
            set_result_label(_("Search failed"));
            set_status_message(_("Search failed") + ": " + from_utf8(result->error));
            // The list still shows the previous query; clear it so the label and the rows agree.
            set_book_list({});
            return;
        }

        const size_t count = result->books.size();
        std::println("Search \"{}\": {} matches, {:.0f} ms", result->query, count, result->elapsed_ms);

        set_book_list(std::move(result->books));

        if (count == 0)
        {
            set_result_label(_("No books found"));
            set_details_html("<p>" + html_escape(_("No books match the query.")) + "</p>");
        }
        else
        {
            set_result_label(wxString::Format(wxPLURAL("Found %s book", "Found %s books", static_cast<int>(count)),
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

        const auto filter = effective_filter();

        std::vector<const litrealm::book_item*> visible;
        visible.reserve(m_catalog.size());

        for (const auto* book : m_catalog)
        {
            if (filter == filter_mode::active && book->is_deleted)
            {
                continue;
            }

            if (filter == filter_mode::deleted && !book->is_deleted)
            {
                continue;
            }

            visible.push_back(book);
        }

        const size_t shown = visible.size();
        set_book_list(std::move(visible));

        std::println("Catalog filter: {} books visible of {}", shown, m_catalog.size());

        wxString label = wxString::Format(wxPLURAL("%s book", "%s books", static_cast<int>(shown)), format_count(shown));

        if (!m_show_deleted && m_catalog.size() > shown)
        {
            // TRANSLATORS: %s is the number of books hidden by the deleted filter.
            label += wxString::Format(_(" (%s hidden as deleted)"), format_count(m_catalog.size() - shown));
        }

        set_result_label(label);
    }

    void MainFrame::set_result_label(const wxString& text)
    {
        m_resultLabel->SetLabel(text);
        // SetLabel() resizes only the label; the sizer keeps its previous allocation, so a longer
        // text would be clipped at the right edge of the search panel until the next layout pass.
        m_searchPanel->Layout();
    }

    void MainFrame::set_book_list(std::vector<const litrealm::book_item*> books)
    {
        long selected = 0;

        if (!books.empty())
        {
            const auto* config = wxConfigBase::Get();
            wxString    saved_path;
            wxLongLong_t saved_id{};

            if (config->Read("library/selected_book_path", &saved_path) &&
                same_library(saved_path, m_library->inpx_path) &&
                config->Read("library/selected_book_id", &saved_id))
            {
                const auto saved = std::ranges::find(books, saved_id, &litrealm::book_item::unique_id);

                if (saved != books.end())
                {
                    selected = static_cast<long>(saved - books.begin());
                }
            }
        }

        // A transient search or filter fallback must not replace the user's saved selection.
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

        update_save_button();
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
        // wxHtmlWindow uses the HTML body colours rather than inheriting the panel palette.
        const wxColour bg_colour   = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW);
        const auto     background  = bg_colour.GetAsString(wxC2S_HTML_SYNTAX);
        const auto     text        = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT).GetAsString(wxC2S_HTML_SYNTAX);
        const bool     dark_bg     = bg_colour.GetLuminance() < 0.5;
        const wxString link_colour = dark_bg ? "#58a6ff" : "#0057b8";

        m_details->SetPage("<html><body bgcolor=\"" + background + "\" text=\"" + text + "\" link=\"" + link_colour + "\">"
                           + m_details_html + m_details_annotation + "</body></html>");
    }

    void MainFrame::on_system_colour_changed(wxSysColourChangedEvent& event)
    {
        const wxPoint scroll = m_details->GetViewStart();
        render_details_html();
        m_details->Scroll(scroll);
        event.Skip();
    }

    void MainFrame::set_save_enabled(const bool enabled)
    {
        m_saveButton->Enable(enabled);
        m_toolBar->EnableTool(wxID_SAVE, enabled);

        if (auto* item = m_fileMenu->FindItem(wxID_SAVE))
        {
            item->Enable(enabled);
        }
    }

    void MainFrame::clear_details()
    {
        m_selected_book = nullptr;
        m_cover_timer.Stop();

        if (m_cover_service)
        {
            m_cover_service->cancel();
        }

        m_cover->Hide();
        m_coverPanel->Layout();
        set_save_enabled(false);

        set_details_html("<p>" + html_escape(_("Select a book to see its details.")) + "</p>");
    }

    void MainFrame::update_details(const litrealm::book_item& book)
    {
        m_selected_book = &book;
        m_cover_timer.Stop();

        if (m_cover_service)
        {
            m_cover_service->cancel();
        }

        m_cover->Hide();
        m_coverPanel->Layout();
        set_save_enabled(true);

        wxString html = "<h2>";
        html += html_escape(from_utf8(book.title));
        html += "</h2><p><b>";

        if (book.authors.empty())
        {
            html += html_escape(_("Unknown author"));
        }
        else
        {
            for (size_t i = 0; i < book.authors.size(); ++i)
            {
                if (i > 0)
                {
                    html += ", ";
                }

                const std::string full = book.authors[i].full_name();
                html += "<a href=\"litrealm://author/" + url_encode_utf8(full) + "\">";
                html += html_escape(from_utf8(full));
                html += "</a>";
            }
        }

        html += "</b></p><table cellpadding=\"2\" cellspacing=\"0\">";

        auto add_row_raw = [&html](const wxString& label, const wxString& raw_html)
        {
            if (raw_html.empty())
            {
                return;
            }

            html += "<tr><td><b>";
            html += html_escape(label);
            html += "</b></td><td>";
            html += raw_html;
            html += "</td></tr>";
        };

        auto add_row = [&add_row_raw](const wxString& label, const wxString& value)
        {
            if (value.empty())
            {
                return;
            }

            add_row_raw(label, html_escape(value));
        };

        if (!book.series.name.empty())
        {
            wxString series_html = "<a href=\"litrealm://series/" + url_encode_utf8(book.series.name) + "\">"
                                   + html_escape(from_utf8(book.series.name)) + "</a>";

            if (book.series.num_in_series > 0)
            {
                series_html += wxString::Format(" #%u", book.series.num_in_series);
            }

            add_row_raw(_("Series"), series_html);
        }

        wxString genres_html;

        for (const auto& genre : book.genres)
        {
            if (!genres_html.empty())
            {
                genres_html += ", ";
            }

            genres_html += "<a href=\"litrealm://genre/" + url_encode_utf8(genre) + "\">"
                           + html_escape(from_utf8(genre)) + "</a>";
        }

        add_row_raw(_("Genres"), genres_html);
        add_row(_("Date"), format_date(book));
        add_row(_("Language"), from_utf8(book.lang));

        if (book.rate >= 0)
        {
            add_row(_("Rating"), wxString::Format("%d / 5", book.rate));
        }

        wxString keywords;

        for (const auto& keyword : book.keywords)
        {
            if (!keywords.empty())
            {
                keywords += ", ";
            }

            keywords += from_utf8(keyword);
        }

        add_row(_("Keywords"), keywords);

        wxString file = from_utf8(book.file.name);
        if (!file.empty())
        {
            wxString extension = from_utf8(book.file.ext);

            while (extension.StartsWith("."))
            {
                extension = extension.Mid(1);
            }

            if (!extension.empty())
            {
                if (!file.EndsWith("."))
                {
                    file += ".";
                }

                file += extension;
            }
        }

        add_row(_("File"), file);

        if (m_library && book.source < m_library->source_archives.size())
        {
            add_row(_("Archive"), to_wx_string(m_library->source_archives[book.source].filename()));
        }

        add_row(_("Size"), format_size(book.file.size));
        add_row(_("LibID"), wxString::Format("%u", book.unique_id));
        add_row(_("Deleted"), book.is_deleted ? _("Yes") : _("No"));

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
        set_details_html(std::move(html));
        m_details->Scroll(0, 0);
        m_cover_timer.StartOnce(150);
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

        update_save_button();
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

        update_save_button();
    }

    void MainFrame::update_save_button()
    {
        const size_t count = m_list ? m_list->GetSelectedCount() : 0;

        if (count > 1)
        {
            m_saveButton->SetLabel(wxString::Format(_("Save %s books"), format_count(count)));
            set_save_enabled(true);
        }
        else
        {
            m_saveButton->SetLabel(_("Save book"));
            set_save_enabled(m_selected_book != nullptr);
        }

        m_detailsPanel->Layout();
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
        save_selected_book();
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
            m_details_annotation = "<hr><h3>" + html_escape(_("Annotation")) + "</h3>" + from_utf8(result->annotation_html);
            render_details_html();
            m_details->Scroll(scroll);
        }

        if (!result->error.empty())
        {
            std::println("Cover failed: {}", result->error);
            m_cover->Hide();
            m_coverPanel->Layout();
            return;
        }

        if (result->bytes.empty())
        {
            m_cover->Hide();
            m_coverPanel->Layout();
            return;
        }

        wxImage image;
        {
            wxLogNull           no_log;
            wxMemoryInputStream stream{result->bytes.data(), result->bytes.size()};
            image.LoadFile(stream, wxBITMAP_TYPE_ANY);
        }

        if (!image.IsOk())
        {
            m_cover->Hide();
            m_coverPanel->Layout();
            return;
        }

        const int    width  = image.GetWidth();
        const int    height = image.GetHeight();
        const double scale  = std::min({1.0, 220.0 / static_cast<double>(width), 300.0 / static_cast<double>(height)});

        if (scale < 1.0)
        {
            image = image.Scale(std::max(1, static_cast<int>(width * scale)),
                                std::max(1, static_cast<int>(height * scale)),
                                wxIMAGE_QUALITY_HIGH);
        }

        m_cover->SetBitmap(wxBitmap(image));
        m_cover->Show();
        m_coverPanel->Layout();
        m_detailsPanel->Layout();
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
            menu.Append(ID_CTX_SAVE, wxString::Format(_("Save %s books..."), format_count(selected_count)));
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

                const auto filter = effective_filter();
                std::vector<const litrealm::book_item*> series_books;

                for (const auto* book : m_catalog)
                {
                    if (filter == filter_mode::active && book->is_deleted) continue;
                    if (filter == filter_mode::deleted && !book->is_deleted) continue;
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
        m_searchCtrl->ChangeValue(from_utf8(query));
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

        // Snapshot before modal dialogs: ShowModal() pumps events that may change selection or m_library.
        const auto library = m_library;

        if (books.size() > batch_export_confirm_threshold)
        {
            const int answer = wxMessageBox(
                wxString::Format(_("Export %s books to the output folder?"), format_count(books.size())),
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
        // wxTextWrapper::Wrap() in wxGenericMessageDialog drops completely empty lines, so use a
        // space-only line to render visual blank separators outside translatable strings.
        constexpr const char* blank_line = "\n \n";
#else
        constexpr const char* blank_line = "\n\n";
#endif

        const wxString folder = to_wx_string(result->output_dir);

        if (result->failed == 0 && result->skipped == 0)
        {
            if (result->succeeded == 1)
            {
                const wxString saved_path = to_wx_string(result->last_path);
                set_status_message(_("Saved:") + " " + saved_path);
                show_message_with_icon(this,
                                       wxString::Format(_("Book saved to:\n%s"), saved_path),
                                       _("Save book"),
                                       wxOK | wxICON_INFORMATION);
            }
            else
            {
                set_status_message(wxString::Format(_("Saved %s books"), format_count(result->succeeded)));
                wxString message = wxString::Format(_("Saved %s books to:\n%s"), format_count(result->succeeded), folder);
                append_file_list(message, result->saved_files);
                show_message_with_icon(this, message, _("Save books"), wxOK | wxICON_INFORMATION);
            }
            return;
        }

        if (result->failed == 0)
        {
            // At least one file was skipped because it already exists.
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
                set_status_message(wxString::Format(_("Skipped %s existing"), format_count(result->skipped)));
            }
            else
            {
                set_status_message(wxString::Format(_("Saved %s, skipped %s"),
                                                    format_count(result->succeeded),
                                                    format_count(result->skipped)));
            }

            const wxString title = (result->succeeded + result->skipped) == 1 ? _("Save book") : _("Save books");
            show_message_with_icon(this, message, title, wxOK | wxICON_WARNING);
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

            show_message_with_icon(this, message, _("Save books"), wxOK | wxICON_WARNING);
            set_status_message(wxString::Format(_("Saved %s, skipped %s, failed %s"),
                                                format_count(result->succeeded),
                                                format_count(result->skipped),
                                                format_count(result->failed)));
        }
    }

    void MainFrame::on_show_deleted(wxCommandEvent& event)
    {
        m_show_deleted = event.IsChecked();

        m_filter = m_show_deleted ? filter_mode::all : filter_mode::active;

        set_show_deleted_ui();
        save_view_settings();

        if (m_library)
        {
            apply_filter();
        }
    }

    void MainFrame::on_filter_active(wxCommandEvent&)
    {
        m_filter = filter_mode::active;
        set_show_deleted_ui();
        save_view_settings();

        if (m_library)
        {
            apply_filter();
        }
    }

    void MainFrame::on_filter_all(wxCommandEvent&)
    {
        m_filter = filter_mode::all;
        set_show_deleted_ui();
        save_view_settings();

        if (m_library)
        {
            apply_filter();
        }
    }

    void MainFrame::on_filter_deleted(wxCommandEvent&)
    {
        m_filter = filter_mode::deleted;
        set_show_deleted_ui();
        save_view_settings();

        if (m_library)
        {
            apply_filter();
        }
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

        long show_deleted = 0;
        config->Read("view/show_deleted", &show_deleted, 0);
        current.show_deleted = show_deleted != 0;

        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        const auto       i18n_dir = to_fs_path(executable.GetPath()) / "assets" / "i18n";

        SettingsDialog dialog{this, current, m_selected_book, i18n_dir};

        if (dialog.ShowModal() != wxID_OK)
        {
            return;
        }

        const auto values           = dialog.values();
        const bool language_changed = values.language != current.language;
        const bool inpx_changed     = values.inpx_path != current.inpx_path;

        if (inpx_changed)
        {
            config->Write("library/inpx_path", values.inpx_path);
        }

        config->Write("library/output_dir", values.output_dir);
        config->Write("ui/language", values.language);
        config->Write("export/filename_template", values.filename_template);
        config->Write("export/format", from_utf8(litrealm::export_format_key(values.export_format)));

        m_show_deleted = values.show_deleted;

        if (!m_show_deleted)
        {
            m_filter = filter_mode::active;
        }
        else if (!current.show_deleted && m_filter == filter_mode::active)
        {
            m_filter = filter_mode::all;
        }

        save_view_settings();
        set_show_deleted_ui();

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
        else
        {
            apply_filter();
        }
    }

    void MainFrame::on_save_book(wxCommandEvent&)
    {
        save_selected_book();
    }

    void MainFrame::on_about(wxCommandEvent&)
    {
        wxMessageBox(_("LitRealm GUI alpha\nA fast INPX library browser."), _("About LitRealm"), wxOK | wxICON_INFORMATION, this);
    }

    void MainFrame::on_exit(wxCommandEvent&)
    {
        Close(true);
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
            return;
        }

        if (m_search_history.size() >= max_search_history)
        {
            m_search_history.erase(m_search_history.begin());
        }

        m_search_history.push_back(query);
        m_search_history_index = m_search_history.size();
    }

    void MainFrame::navigate_search_history(const int delta)
    {
        if (m_loading || !m_library || m_search_history.empty())
        {
            return;
        }

        int target = static_cast<int>(m_search_history_index) - 1 + delta;
        if (target < 0 || target >= static_cast<int>(m_search_history.size()))
        {
            return;
        }

        m_search_history_index = static_cast<size_t>(target) + 1;
        m_navigating_history   = true;
        m_search_timer.Stop();
        m_searchCtrl->ChangeValue(from_utf8(m_search_history[static_cast<size_t>(target)]));
        start_search();
        m_navigating_history = false;
    }

    void MainFrame::open_output_folder()
    {
        wxString directory;
        wxConfigBase::Get()->Read("library/output_dir", &directory);

        if (directory.empty())
        {
            wxMessageBox(_("No output folder is configured yet."), _("Open output folder"), wxOK | wxICON_INFORMATION, this);
            return;
        }

        std::error_code ec;
        if (!std::filesystem::is_directory(to_fs_path(directory), ec))
        {
            wxMessageBox(_("The configured output folder does not exist."), _("Open output folder"), wxOK | wxICON_ERROR, this);
            return;
        }

        wxLaunchDefaultApplication(directory);
    }

    void MainFrame::on_char_hook(wxKeyEvent& event)
    {
        const int  key   = event.GetKeyCode();
        const bool ctrl  = event.ControlDown();
        const bool alt   = event.AltDown();
        const bool shift = event.ShiftDown();
        const auto* focus = wxWindow::FindFocus();

        // Ctrl+F: focus search box and select text.
        if (ctrl && !alt && !shift && (key == 'F' || key == 'f'))
        {
            if (m_searchCtrl->IsEnabled())
            {
                m_searchCtrl->SetFocus();
                m_searchCtrl->SelectAll();
            }
            return;
        }

        // Ctrl+Shift+O: open output folder in system file manager.
        if (ctrl && !alt && shift && (key == 'O' || key == 'o'))
        {
            open_output_folder();
            return;
        }

        // Alt+Left / Alt+Right: navigate search history.
        if (alt && !ctrl && !shift && (key == WXK_LEFT || key == WXK_RIGHT))
        {
            navigate_search_history(key == WXK_LEFT ? -1 : 1);
            return;
        }

        // '/': focus search box when the book list has focus.
        if (!ctrl && !alt && !shift && key == '/' && is_descendant_or_self(focus, m_list))
        {
            if (m_searchCtrl->IsEnabled())
            {
                m_searchCtrl->SetFocus();
                m_searchCtrl->SelectAll();
            }
            return;
        }

        // Esc in search box: clear search if non-empty, else move focus to list.
        if (!ctrl && !alt && !shift && key == WXK_ESCAPE && is_descendant_or_self(focus, m_searchCtrl))
        {
            if (!m_searchCtrl->IsEmpty())
            {
                m_search_timer.Stop();
                m_search_service->cancel();
                m_searchCtrl->ChangeValue(wxEmptyString);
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
        if (!ctrl && !alt && !shift && key == WXK_DOWN && is_descendant_or_self(focus, m_searchCtrl))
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
            const wxString label = wxString::Format("%zu. %s", i + 1, escape_menu_label(to_wx_string(m_recent_libraries[i])));
            m_recent_menu->Append(ID_RECENT_FIRST + static_cast<int>(i), label);
        }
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
