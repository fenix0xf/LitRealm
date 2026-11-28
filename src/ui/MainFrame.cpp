#include "pch.hpp"

#include "ui/MainFrame.hpp"

#include "ui/BookListCtrl.hpp"

#include <wx/statbmp.h>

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
        m_saveButton->Enable(false);
        m_toolBar->EnableTool(wxID_SAVE, false);
        m_searchCtrl->Enable(false);

        m_detailsPanel->Layout();
        m_coverPanel->Layout();
        Layout();

        Bind(wxEVT_MENU, &MainFrame::on_open_library, this, wxID_OPEN);
        Bind(wxEVT_TOOL, &MainFrame::on_open_library, this, wxID_OPEN);

        Bind(wxEVT_MENU, &MainFrame::on_settings, this, ID_SETTINGS);
        Bind(wxEVT_TOOL, &MainFrame::on_settings, this, ID_SETTINGS);

        Bind(wxEVT_TOOL, &MainFrame::on_save_book, this, wxID_SAVE);
        Bind(wxEVT_BUTTON, &MainFrame::on_save_book, this, ID_SAVE_BOOK);

        Bind(wxEVT_MENU, &MainFrame::on_show_deleted, this, ID_SHOW_DELETED);
        Bind(wxEVT_TOOL, &MainFrame::on_show_deleted, this, ID_SHOW_DELETED);

        Bind(wxEVT_MENU, &MainFrame::on_about, this, wxID_ABOUT);
        Bind(wxEVT_MENU, &MainFrame::on_exit, this, wxID_EXIT);

        if (auto* item = m_viewMenu->FindItem(ID_FILTER_DELETED))
        {
            item->Enable(false);
        }

        if (auto* item = m_viewMenu->FindItem(ID_FILTER_ALL))
        {
            item->Enable(false);
        }

        set_placeholder();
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
        wxMessageBox(_("Library loading will be wired in the next step."), _("Open library"), wxOK | wxICON_INFORMATION, this);
    }

    void MainFrame::on_settings(wxCommandEvent&)
    {
        wxMessageBox(_("The settings dialog will be added in a later step."), _("Settings"), wxOK | wxICON_INFORMATION, this);
    }

    void MainFrame::on_save_book(wxCommandEvent&)
    {
        wxMessageBox(_("Select a book and configure the output folder first."), _("Save book"), wxOK | wxICON_INFORMATION, this);
    }

    void MainFrame::on_show_deleted(wxCommandEvent& event)
    {
        m_show_deleted = event.IsChecked();

        if (auto* item = m_viewMenu->FindItem(ID_SHOW_DELETED))
        {
            item->Check(m_show_deleted);
        }

        m_toolBar->ToggleTool(ID_SHOW_DELETED, m_show_deleted);

        if (auto* item = m_viewMenu->FindItem(ID_FILTER_DELETED))
        {
            item->Enable(m_show_deleted);
        }

        if (auto* item = m_viewMenu->FindItem(ID_FILTER_ALL))
        {
            item->Enable(m_show_deleted);
        }

        if (!m_show_deleted)
        {
            if (auto* item = m_viewMenu->FindItem(ID_FILTER_ACTIVE))
            {
                item->Check(true);
            }
        }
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
