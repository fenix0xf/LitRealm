///////////////////////////////////////////////////////////////////////////
// C++ code generated with wxFormBuilder (version 4.2.1-0-g80c4cb6)
// http://www.wxformbuilder.org/
//
// PLEASE DO *NOT* EDIT THIS FILE!
///////////////////////////////////////////////////////////////////////////

#include "pch.hpp"

#include "LitRealmFrames.h"

///////////////////////////////////////////////////////////////////////////
using namespace ui::gen;

MainFrameBase::MainFrameBase( wxWindow* parent, wxWindowID id, const wxString& title, const wxPoint& pos, const wxSize& size, long style ) : wxFrame( parent, id, title, pos, size, style )
{
	this->SetSizeHints( wxDefaultSize, wxDefaultSize );

	m_menuBar = new wxMenuBar( 0 );
	m_fileMenu = new wxMenu();
	wxMenuItem* m_openItem;
	m_openItem = new wxMenuItem( m_fileMenu, wxID_OPEN, wxString( _("Open...") ) + wxT('\t') + wxT("Ctrl+O"), wxEmptyString, wxITEM_NORMAL );
	m_fileMenu->Append( m_openItem );

	wxMenuItem* m_saveItem;
	m_saveItem = new wxMenuItem( m_fileMenu, wxID_SAVE, wxString( _("Save book") ) + wxT('\t') + wxT("Ctrl+S"), wxEmptyString, wxITEM_NORMAL );
	m_fileMenu->Append( m_saveItem );

	wxMenuItem* m_settingsItem;
	m_settingsItem = new wxMenuItem( m_fileMenu, ID_SETTINGS, wxString( _("Settings...") ) + wxT('\t') + wxT("Ctrl+,"), wxEmptyString, wxITEM_NORMAL );
	m_fileMenu->Append( m_settingsItem );

	m_fileMenu->AppendSeparator();

	wxMenuItem* m_exitItem;
	m_exitItem = new wxMenuItem( m_fileMenu, wxID_EXIT, wxString( _("Exit") ) + wxT('\t') + wxT("Alt+F4"), wxEmptyString, wxITEM_NORMAL );
	m_fileMenu->Append( m_exitItem );

	m_menuBar->Append( m_fileMenu, _("File") );

	m_viewMenu = new wxMenu();
	wxMenuItem* m_showDeletedItem;
	m_showDeletedItem = new wxMenuItem( m_viewMenu, ID_SHOW_DELETED, wxString( _("Show deleted books") ) , wxEmptyString, wxITEM_CHECK );
	m_viewMenu->Append( m_showDeletedItem );

	m_viewMenu->AppendSeparator();

	wxMenuItem* m_filterActiveItem;
	m_filterActiveItem = new wxMenuItem( m_viewMenu, ID_FILTER_ACTIVE, wxString( _("Active only") ) , wxEmptyString, wxITEM_RADIO );
	m_viewMenu->Append( m_filterActiveItem );
	m_filterActiveItem->Check( true );

	wxMenuItem* m_filterAllItem;
	m_filterAllItem = new wxMenuItem( m_viewMenu, ID_FILTER_ALL, wxString( _("All books") ) , wxEmptyString, wxITEM_RADIO );
	m_viewMenu->Append( m_filterAllItem );

	wxMenuItem* m_filterDeletedItem;
	m_filterDeletedItem = new wxMenuItem( m_viewMenu, ID_FILTER_DELETED, wxString( _("Deleted only") ) , wxEmptyString, wxITEM_RADIO );
	m_viewMenu->Append( m_filterDeletedItem );

	m_menuBar->Append( m_viewMenu, _("View") );

	m_helpMenu = new wxMenu();
	wxMenuItem* m_aboutItem;
	m_aboutItem = new wxMenuItem( m_helpMenu, wxID_ABOUT, wxString( _("About") ) , wxEmptyString, wxITEM_NORMAL );
	m_helpMenu->Append( m_aboutItem );

	m_menuBar->Append( m_helpMenu, _("Help") );

	this->SetMenuBar( m_menuBar );

	m_toolBar = this->CreateToolBar( wxTB_HORIZONTAL, wxID_ANY );
	m_toolOpen = m_toolBar->AddTool( wxID_OPEN, _("Open"), wxArtProvider::GetBitmap( wxASCII_STR(wxART_FILE_OPEN), wxASCII_STR(wxART_TOOLBAR) ), wxNullBitmap, wxITEM_NORMAL, wxEmptyString, wxEmptyString, NULL );

	m_toolSave = m_toolBar->AddTool( wxID_SAVE, _("Save"), wxArtProvider::GetBitmap( wxASCII_STR(wxART_FILE_SAVE), wxASCII_STR(wxART_TOOLBAR) ), wxNullBitmap, wxITEM_NORMAL, wxEmptyString, wxEmptyString, NULL );

	m_toolSettings = m_toolBar->AddTool( ID_SETTINGS, _("Settings"), wxArtProvider::GetBitmap( wxASCII_STR(wxART_HELP_SETTINGS), wxASCII_STR(wxART_TOOLBAR) ), wxNullBitmap, wxITEM_NORMAL, wxEmptyString, wxEmptyString, NULL );

	m_toolShowDeleted = m_toolBar->AddTool( ID_SHOW_DELETED, _("Show deleted"), wxArtProvider::GetBitmap( wxASCII_STR(wxART_TICK_MARK), wxASCII_STR(wxART_TOOLBAR) ), wxNullBitmap, wxITEM_CHECK, wxEmptyString, wxEmptyString, NULL );

	m_toolBar->Realize();

	wxBoxSizer* m_mainSizer;
	m_mainSizer = new wxBoxSizer( wxVERTICAL );

	m_searchPanel = new wxPanel( this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL );
	wxBoxSizer* m_searchSizer;
	m_searchSizer = new wxBoxSizer( wxHORIZONTAL );

	m_searchCtrl = new wxSearchCtrl( m_searchPanel, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER );
	#ifndef __WXMAC__
	m_searchCtrl->ShowSearchButton( true );
	#endif
	m_searchCtrl->ShowCancelButton( true );
	m_searchSizer->Add( m_searchCtrl, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 5 );

	m_resultLabel = new wxStaticText( m_searchPanel, wxID_ANY, _("Type at least 3 characters in each word"), wxDefaultPosition, wxDefaultSize, 0 );
	m_resultLabel->Wrap( -1 );
	m_searchSizer->Add( m_resultLabel, 0, wxALIGN_CENTER_VERTICAL | wxALL, 5 );


	m_searchPanel->SetSizer( m_searchSizer );
	m_searchPanel->Layout();
	m_searchSizer->Fit( m_searchPanel );
	m_mainSizer->Add( m_searchPanel, 0, wxEXPAND | wxALL, 5 );

	m_splitter = new wxSplitterWindow( this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxSP_3D | wxSP_LIVE_UPDATE );
	m_splitter->Connect( wxEVT_IDLE, wxIdleEventHandler( MainFrameBase::m_splitterOnIdle ), NULL, this );
	m_splitter->SetMinimumPaneSize( 200 );

	m_listPanel = new wxPanel( m_splitter, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL );
	m_detailsPanel = new wxPanel( m_splitter, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL );
	wxBoxSizer* m_detailsSizer;
	m_detailsSizer = new wxBoxSizer( wxVERTICAL );

	m_coverPanel = new wxPanel( m_detailsPanel, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL );
	m_coverPanel->SetMinSize( wxSize( 220,160 ) );

	m_detailsSizer->Add( m_coverPanel, 0, wxEXPAND | wxALL, 5 );

	m_details = new wxHtmlWindow( m_detailsPanel, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxHW_SCROLLBAR_AUTO );
	m_detailsSizer->Add( m_details, 1, wxEXPAND | wxALL, 5 );

	m_saveButton = new wxButton( m_detailsPanel, ID_SAVE_BOOK, _("Save book"), wxDefaultPosition, wxDefaultSize, 0 );
	m_detailsSizer->Add( m_saveButton, 0, wxALIGN_RIGHT | wxALL, 5 );


	m_detailsPanel->SetSizer( m_detailsSizer );
	m_detailsPanel->Layout();
	m_detailsSizer->Fit( m_detailsPanel );
	m_splitter->SplitVertically( m_listPanel, m_detailsPanel, 760 );
	m_mainSizer->Add( m_splitter, 1, wxEXPAND | wxALL, 5 );


	this->SetSizer( m_mainSizer );
	this->Layout();
	m_statusBar = this->CreateStatusBar( 2, wxSTB_SIZEGRIP, wxID_ANY );

	this->Centre( wxBOTH );
}

MainFrameBase::~MainFrameBase()
{
}
