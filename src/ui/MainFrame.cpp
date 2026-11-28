#include "pch.hpp"

#include "ui/MainFrame.hpp"

#include "ui/BookListCtrl.hpp"
#include "ui/BookSort.hpp"
#include "ui/Format.hpp"
#include "ui/SearchService.hpp"

#include "inpx/inpx_loader.hpp"

#include <wx/config.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/statbmp.h>
#include <wx/thread.h>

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

    std::filesystem::path to_fs_path(const wxString& text)
    {
#ifdef _WIN32
        return std::filesystem::path{text.ToStdWstring()};
#else
        return std::filesystem::path{text.ToStdString(wxConvUTF8)};
#endif
    }

    wxString to_wx_string(const std::filesystem::path& path)
    {
#ifdef _WIN32
        return wxString{path.wstring()};
#else
        return wxString::FromUTF8(path.string().c_str());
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

        const wxIcon icon{"assets/LitRealm.ico", wxBITMAP_TYPE_ANY};
        SetIcon(icon);

        const int status_widths[] = {-3, -1};
        m_statusBar->SetStatusWidths(2, status_widths);

        m_list = new BookListCtrl(m_listPanel);
        auto* list_sizer = new wxBoxSizer(wxVERTICAL);
        list_sizer->Add(m_list, 1, wxEXPAND);
        m_listPanel->SetSizer(list_sizer);

        m_cover = new wxStaticBitmap(m_coverPanel, wxID_ANY, wxNullBitmap);
        auto* cover_sizer = new wxBoxSizer(wxVERTICAL);
        cover_sizer->Add(m_cover, 1, wxALIGN_CENTER | wxALL, 5);
        m_coverPanel->SetSizer(cover_sizer);
        m_cover->Hide();

        m_details->SetBorders(0);

        m_search_timer.SetOwner(this, ID_SEARCH_TIMER);
        m_load_timer.SetOwner(this, ID_LOAD_TIMER);

        m_search_service = std::make_unique<SearchService>(this);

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

        long result_limit = 2000;
        config->Read("search/result_limit", &result_limit, 2000);
        m_result_limit = static_cast<size_t>(std::clamp<long>(result_limit, 100, 1000000));

        m_searchCtrl->Enable(false);
        m_list->Enable(false);
        m_saveButton->Enable(false);
        m_toolBar->EnableTool(wxID_SAVE, false);

        Bind(wxEVT_MENU, &MainFrame::on_open_library, this, wxID_OPEN);
        Bind(wxEVT_TOOL, &MainFrame::on_open_library, this, wxID_OPEN);

        Bind(wxEVT_MENU, &MainFrame::on_settings, this, ID_SETTINGS);
        Bind(wxEVT_TOOL, &MainFrame::on_settings, this, ID_SETTINGS);

        Bind(wxEVT_TOOL, &MainFrame::on_save_book, this, wxID_SAVE);
        Bind(wxEVT_BUTTON, &MainFrame::on_save_book, this, ID_SAVE_BOOK);

        Bind(wxEVT_MENU, &MainFrame::on_show_deleted, this, ID_SHOW_DELETED);
        Bind(wxEVT_TOOL, &MainFrame::on_show_deleted, this, ID_SHOW_DELETED);

        Bind(wxEVT_MENU, &MainFrame::on_filter_active, this, ID_FILTER_ACTIVE);
        Bind(wxEVT_MENU, &MainFrame::on_filter_all, this, ID_FILTER_ALL);
        Bind(wxEVT_MENU, &MainFrame::on_filter_deleted, this, ID_FILTER_DELETED);

        Bind(wxEVT_MENU, &MainFrame::on_about, this, wxID_ABOUT);
        Bind(wxEVT_MENU, &MainFrame::on_exit, this, wxID_EXIT);

        Bind(wxEVT_TEXT, &MainFrame::on_search_text, this);
        Bind(wxEVT_TEXT_ENTER, &MainFrame::on_search_enter, this);
        Bind(wxEVT_SEARCHCTRL_CANCEL_BTN, &MainFrame::on_search_cancel, this);
        Bind(wxEVT_TIMER, &MainFrame::on_search_timer, this, ID_SEARCH_TIMER);
        Bind(wxEVT_TIMER, &MainFrame::on_load_timer, this, ID_LOAD_TIMER);
        Bind(EVT_SEARCH_RESULTS, &MainFrame::on_search_results, this);
        Bind(EVT_LIBRARY_LOADED, &MainFrame::on_library_loaded, this);

        set_show_deleted_ui();
        set_placeholder();
    }

    MainFrame::~MainFrame()
    {
        m_search_timer.Stop();
        m_load_timer.Stop();

        if (m_search_service)
        {
            m_search_service->stop();
        }

        if (m_load_thread.joinable())
        {
            m_load_thread.join();
        }
    }

    void MainFrame::open_library(const std::filesystem::path& path)
    {
        load_library(path);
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

        if (std::filesystem::exists(path))
        {
            load_library(path);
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
        m_resultLabel->SetLabel(_("Open a library to start"));

        wxString html = "<html><body><h2>";
        html += _("LitRealm");
        html += "</h2><p>";
        html += _("Open an INPX library to browse and search books.");
        html += "</p></body></html>";
        m_details->SetPage(html);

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
        m_load_progress.files_done.store(0);
        m_load_progress.books.store(0);
        m_load_progress.files_total.store(0);

        m_searchCtrl->Enable(false);
        m_list->Enable(false);
        m_saveButton->Enable(false);
        m_toolBar->EnableTool(wxID_OPEN, false);

        if (auto* item = m_fileMenu->FindItem(wxID_OPEN))
        {
            item->Enable(false);
        }

        SetStatusText(_("Loading library..."), 0);
        SetStatusText(to_wx_string(path.filename()), 1);
        m_load_timer.Start(100);

        m_load_thread = std::jthread([this, path]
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
                    result->catalog    = make_sorted_catalog(*result->collection);
                }
            }
            catch (const std::exception& e)
            {
                result->error = e.what();
            }

            auto* event = new wxThreadEvent{EVT_LIBRARY_LOADED};
            event->SetPayload(result);
            wxQueueEvent(this, event);
        });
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
            SetStatusText(_("Loading") + " " + format_count(done) + "/" + format_count(total) + ", " + format_count(books) + " "
                              + _("books"),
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
            return;
        }

        if (!result->error.empty())
        {
            std::println("Library load failed: {}", result->error);
            wxMessageBox(from_utf8(result->error), _("Library load failed"), wxOK | wxICON_ERROR, this);
            SetStatusText(_("Library load failed"), 0);

            if (m_library)
            {
                m_searchCtrl->Enable(true);
                m_list->Enable(true);
            }
            else
            {
                set_placeholder();
            }

            return;
        }

        m_library = result->collection;
        m_catalog = std::move(result->catalog);

        std::println("Loaded {} books", m_catalog.size());

        m_search_service->cancel();
        m_searchCtrl->ChangeValue(wxEmptyString);
        m_current_query.clear();
        m_searchCtrl->Enable(true);
        m_list->Enable(true);

        SetStatusText(_("Library loaded"), 0);

        wxString status = _("Library");
        if (!m_library->collection_name.empty())
        {
            status = from_utf8(m_library->collection_name);
        }

        if (!m_library->version.empty())
        {
            status += " " + from_utf8(m_library->version);
        }

        status += " | " + format_count(m_catalog.size()) + " " + _("books");
        SetStatusText(status, 1);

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
    }

    void MainFrame::on_search_text(wxCommandEvent&)
    {
        if (!m_library)
        {
            return;
        }

        m_search_timer.StartOnce(200);
    }

    void MainFrame::on_search_enter(wxCommandEvent&)
    {
        m_search_timer.Stop();
        start_search();
    }

    void MainFrame::on_search_cancel(wxCommandEvent&)
    {
        m_search_timer.Stop();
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
        m_list->SetBooks({});
        m_resultLabel->SetLabel(_("Type at least 3 characters in each word"));

        wxString html = "<html><body><p>";
        html += _("Type at least 3 characters in each word to search.");
        html += "</p></body></html>";
        m_details->SetPage(html);
    }

    void MainFrame::start_search()
    {
        if (!m_library)
        {
            return;
        }

        const std::string query = m_searchCtrl->GetValue().ToStdString(wxConvUTF8);
        const std::string normalized = litrealm::book_index::normalize(query);
        const auto        tokens     = litrealm::detail::split_whitespace(normalized);

        if (tokens.empty())
        {
            m_current_query.clear();
            apply_filter();
            return;
        }

        for (auto token : tokens)
        {
            if (litrealm::book_index::codepoint_count(token) < litrealm::u8trigram::size)
            {
                m_current_query = query;
                show_short_query_hint();
                return;
            }
        }

        m_current_query = query;
        m_resultLabel->SetLabel(_("Searching..."));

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

        m_search_service->search(m_library, query, {.filter = filter}, m_result_limit);
    }

    void MainFrame::on_search_results(wxThreadEvent& event)
    {
        const auto result = event.GetPayload<std::shared_ptr<search_result>>();

        if (!result || result->query != m_current_query)
        {
            return;
        }

        std::println("Search \"{}\": {} shown, {} total, {:.0f} ms",
                     result->query,
                     result->books.size(),
                     result->total,
                     result->elapsed_ms);

        m_list->SetBooks(result->books);

        if (result->total == 0)
        {
            m_resultLabel->SetLabel(_("No books found"));

            wxString html = "<html><body><p>";
            html += _("No books match the query.");
            html += "</p></body></html>";
            m_details->SetPage(html);
        }
        else
        {
            wxString label = _("Found") + " " + format_count(result->total) + " " + _("books");

            if (result->books.size() < result->total)
            {
                label += ", " + _("showing first") + " " + format_count(result->books.size());
            }

            m_resultLabel->SetLabel(label);
            SetStatusText(_("Search finished in") + " " + wxString::Format("%.0f ms", result->elapsed_ms), 0);

            if (!result->books.empty())
            {
                m_list->Select(0);
                m_list->Focus(0);
                m_list->EnsureVisible(0);
            }
        }
    }

    void MainFrame::apply_filter()
    {
        if (!m_library)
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
        m_list->SetBooks(std::move(visible));

        std::println("Catalog filter: {} books visible of {}", shown, m_catalog.size());

        wxString label = format_count(shown) + " " + _("books");

        if (!m_show_deleted && m_catalog.size() > shown)
        {
            label += " (" + format_count(m_catalog.size() - shown) + " " + _("deleted hidden") + ")";
        }

        m_resultLabel->SetLabel(label);

        wxString html = "<html><body><p>";
        html += _("Select a book to see its details.");
        html += "</p></body></html>";
        m_details->SetPage(html);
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
        wxMessageBox(_("The settings dialog will be added in a later step."), _("Settings"), wxOK | wxICON_INFORMATION, this);
    }

    void MainFrame::on_save_book(wxCommandEvent&)
    {
        wxMessageBox(_("Select a book and configure the output folder first."), _("Save book"), wxOK | wxICON_INFORMATION, this);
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
