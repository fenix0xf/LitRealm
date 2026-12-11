#include "pch.hpp"

#include "ui/MainFrame.hpp"

#include "ui/BookListCtrl.hpp"
#include "ui/BookSort.hpp"
#include "ui/CoverService.hpp"
#include "ui/Format.hpp"
#include "ui/SearchService.hpp"
#include "ui/SettingsDialog.hpp"

#include "books_export.hpp"

#include "inpx/inpx_loader.hpp"

#include <wx/config.h>
#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/settings.h>
#include <wx/statbmp.h>
#include <wx/stdpaths.h>

wxDEFINE_EVENT(EVT_LIBRARY_LOADED, wxThreadEvent);

namespace
{
    struct load_result
    {
        std::filesystem::path                               path;
        std::shared_ptr<litrealm::book_collection>          collection;
        std::vector<const litrealm::book_item*>             catalog;
        std::string                                         error;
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
            const wxIcon icon{to_wx_string(to_fs_path(executable.GetPath()) / "assets" / "LitRealm.ico"), wxBITMAP_TYPE_ANY};
            if (icon.IsOk())
            {
                SetIcon(icon);
            }
        }

        const int status_widths[] = {-3, -1};
        m_statusBar->SetStatusWidths(2, status_widths);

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

        m_details->SetBorders(0);

        m_search_timer.SetOwner(this, ID_SEARCH_TIMER);
        m_load_timer.SetOwner(this, ID_LOAD_TIMER);
        m_cover_timer.SetOwner(this, ID_COVER_TIMER);

        m_search_service = std::make_unique<SearchService>(this);
        m_cover_service  = std::make_unique<CoverService>(this);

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
        Bind(wxEVT_SYS_COLOUR_CHANGED, &MainFrame::on_system_colour_changed, this);

        m_list->Bind(wxEVT_LIST_ITEM_SELECTED, &MainFrame::on_list_selected, this);
        m_list->Bind(wxEVT_LIST_ITEM_ACTIVATED, &MainFrame::on_list_activated, this);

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

        if (m_load_thread.joinable())
        {
            m_load_thread.join();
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

        SetStatusText(_("Open a library to start"), 0);
        SetStatusText(_("No library loaded"), 1);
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

        SetStatusText(_("Loading library..."), 0);
        SetStatusText(to_wx_string(path.filename()), 1);
        m_load_timer.Start(100);

        auto absolute_path = std::filesystem::absolute(path, ec);

        try
        {
            m_load_thread = std::jthread([this, path = ec ? path : std::move(absolute_path)]
            {
                auto result  = std::make_shared<load_result>();
                result->path = path;

                try
                {
                    litrealm::inpx_loader loader;
                    auto                  loaded = loader.load(path, &m_load_progress);

                    if (!loaded)
                    {
                        result->error = loaded.error();
                    }
                    else
                    {
                        result->collection = std::make_shared<litrealm::book_collection>(std::move(*loaded));
                        result->catalog    = make_sorted_catalog(*result->collection, &m_load_progress.cancel);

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
                SetStatusText(_("Library loaded"), 0);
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
        set_placeholder();
        m_library.reset();
        m_catalog.clear();
        m_current_query.clear();

        // A load that finishes after the request would write its own path; keep the cleared state.
        wxConfigBase* config = wxConfigBase::Get();
        config->Write("library/inpx_path", wxString{});
        config->Flush();
    }

    void MainFrame::update_library_status()
    {
        wxString status = _("Library");
        if (!m_library->collection_name.empty())
        {
            status = from_utf8(m_library->collection_name);
        }

        if (!m_library->version.empty())
        {
            status += " " + from_utf8(m_library->version);
        }

        status += " | " + wxString::Format(wxPLURAL("%s book", "%s books", static_cast<int>(m_catalog.size())),
                                           format_count(m_catalog.size()));

        if (!m_library->failed_items.empty())
        {
            // A failed worker or a bad line leaves the library incomplete; the count is the number of
            // failed entries, not of books, because the books of a failed file are unknown.
            const auto skipped = m_library->failed_items.size();
            status += " | " +
                      wxString::Format(wxPLURAL("%s item skipped", "%s items skipped", static_cast<int>(skipped)),
                                       format_count(skipped));
        }

        SetStatusText(status, 1);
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
            SetStatusText(_("Preparing catalog..."), 0);
        }
        else
        {
            SetStatusText(wxString::Format(wxPLURAL("Loading %s/%s, %s book", "Loading %s/%s, %s books", static_cast<int>(books)),
                                           format_count(done),
                                           format_count(total),
                                           format_count(books)),
                          0);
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
            SetStatusText(_("Library load failed"), 0);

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
        m_list->SetBooks({});

        m_library = result->collection;
        m_catalog = std::move(result->catalog);

        std::println("Loaded {} books", m_catalog.size());

        m_searchCtrl->ChangeValue(wxEmptyString);
        m_current_query.clear();
        m_searchCtrl->Enable(true);
        m_list->Enable(true);

        SetStatusText(_("Library loaded"), 0);
        update_library_status();

        wxString title = "LitRealm";
        if (!m_library->collection_name.empty())
        {
            title += " - " + from_utf8(m_library->collection_name);
        }
        SetTitle(title);

        wxConfigBase::Get()->Write("library/inpx_path", to_wx_string(result->path));
        wxConfigBase::Get()->Flush();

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
        set_result_label(_("Type at least 3 characters in each word"));

        set_details_html("<p>" + html_escape(_("Type at least 3 characters in each word to search.")) + "</p>");
    }

    void MainFrame::start_search()
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const std::string query      = m_searchCtrl->GetValue().ToStdString(wxConvUTF8);
        const std::string normalized = litrealm::book_index::normalize(query);

        // Any start_search() invalidates the request that is still in flight: it either replaces it
        // below or leaves the UI without a search result to wait for.
        m_search_service->cancel();

        if (normalized.empty())
        {
            m_current_query.clear();
            apply_filter();
            return;
        }

        const auto all_tokens = litrealm::book_index::search_tokens(normalized);

        size_t usable_tokens = 0;

        for (auto token : all_tokens)
        {
            if (litrealm::book_index::codepoint_count(token) >= litrealm::u8trigram::size)
            {
                ++usable_tokens;
            }
        }

        if (usable_tokens == 0)
        {
            if (query.find_first_not_of(" \t\r\n") == std::string::npos)
            {
                m_current_query.clear();
                apply_filter();
            }
            else
            {
                m_current_query = query;
                show_short_query_hint();
            }

            return;
        }

        m_current_query = query;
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

        m_search_service->search(m_library, query, {.filter = filter});
    }

    void MainFrame::on_search_results(wxThreadEvent& event)
    {
        const auto result = event.GetPayload<std::shared_ptr<search_result>>();

        // Results of a superseded search may still be queued; their books can outlive a replaced library.
        if (m_loading || !result || result->generation != m_search_service->generation())
        {
            return;
        }

        if (!result->error.empty())
        {
            std::println("Search \"{}\" failed: {}", result->query, result->error);
            set_result_label(_("Search failed"));
            SetStatusText(_("Search failed") + ": " + from_utf8(result->error), 0);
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

        SetStatusText(wxString::Format(_("Search finished in %.0f ms"), result->elapsed_ms), 0);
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

        if (const long previous = m_list->GetSelectedBookIndex(); previous >= 0)
        {
            m_list->Select(previous, false);
        }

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
    }

    void MainFrame::set_details_html(wxString html)
    {
        m_details_html = std::move(html);
        render_details_html();
    }

    void MainFrame::render_details_html()
    {
        // wxHtmlWindow uses the HTML body colours rather than inheriting the panel palette.
        const auto background = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW).GetAsString(wxC2S_HTML_SYNTAX);
        const auto text = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT).GetAsString(wxC2S_HTML_SYNTAX);
        m_details->SetPage("<html><body bgcolor=\"" + background + "\" text=\"" + text + "\">" +
                           m_details_html + "</body></html>");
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
        html += html_escape(format_authors(book, false));
        html += "</b></p><table cellpadding=\"2\" cellspacing=\"0\">";

        auto add_row = [&html](const wxString& label, const wxString& value)
        {
            if (value.empty())
            {
                return;
            }

            html += "<tr><td><b>";
            html += html_escape(label);
            html += "</b></td><td>";
            html += html_escape(value);
            html += "</td></tr>";
        };

        add_row(_("Series"), format_series(book));

        wxString genres;

        for (const auto& genre : book.genres)
        {
            if (!genres.empty())
            {
                genres += ", ";
            }

            genres += from_utf8(genre);
        }

        add_row(_("Genres"), genres);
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

    void MainFrame::on_list_selected(wxListEvent&)
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const auto* book = m_list->GetBook(m_list->GetSelectedBookIndex());

        if (!book)
        {
            clear_details();
        }
        else if (book != m_selected_book)
        {
            remember_book(*book);
            update_details(*book);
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
        save_selected_book();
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

    void MainFrame::save_selected_book()
    {
        if (!m_library || !m_selected_book)
        {
            return;
        }

        // Snapshot before request_output_dir(): its modal wxDirDialog pumps events that may clear or
        // replace m_selected_book or m_library while the dialog is open.
        const auto  library = m_library;
        const auto* book    = m_selected_book;

        const auto output_dir = request_output_dir();

        if (output_dir.empty())
        {
            return;
        }

        wxConfigBase* config = wxConfigBase::Get();
        wxString      filename_template;
        config->Read("export/filename_template", &filename_template, from_utf8(litrealm::default_filename_template));

        const auto exported = litrealm::export_book(*library,
                                                    *book,
                                                    output_dir,
                                                    filename_template.ToStdString(wxConvUTF8));

        if (!exported)
        {
            std::println("Export failed: {}", exported.error());
            wxMessageBox(from_utf8(exported.error()), _("Save book"), wxOK | wxICON_ERROR, this);
            SetStatusText(_("Export failed"), 0);
            return;
        }

        SetStatusText(_("Saved:") + " " + to_wx_string(*exported), 0);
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
}
