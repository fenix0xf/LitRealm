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

SettingsDialogBase::SettingsDialogBase( wxWindow* parent, wxWindowID id, const wxString& title, const wxPoint& pos, const wxSize& size, long style ) : wxDialog( parent, id, title, pos, size, style )
{
	this->SetSizeHints( wxDefaultSize, wxDefaultSize );

	wxBoxSizer* m_settingsSizer;
	m_settingsSizer = new wxBoxSizer( wxVERTICAL );

	wxBoxSizer* m_inpxSizer;
	m_inpxSizer = new wxBoxSizer( wxHORIZONTAL );

	m_inpxLabel = new wxStaticText( this, wxID_ANY, _("Library (INPX):"), wxDefaultPosition, wxDefaultSize, 0 );
	m_inpxLabel->Wrap( -1 );
	m_inpxSizer->Add( m_inpxLabel, 0, wxALIGN_CENTER_VERTICAL | wxALL, 5 );

	m_inpxPicker = new wxFilePickerCtrl( this, wxID_ANY, wxEmptyString, _("Select a file"), _("INPX files (*.inpx)|*.inpx|All files (*.*)|*.*"), wxDefaultPosition, wxDefaultSize, wxFLP_OPEN | wxFLP_FILE_MUST_EXIST );
	m_inpxSizer->Add( m_inpxPicker, 1, wxEXPAND | wxALL, 5 );


	m_settingsSizer->Add( m_inpxSizer, 0, wxEXPAND | wxALL, 5 );

	wxBoxSizer* m_outputSizer;
	m_outputSizer = new wxBoxSizer( wxHORIZONTAL );

	m_outputLabel = new wxStaticText( this, wxID_ANY, _("Output folder:"), wxDefaultPosition, wxDefaultSize, 0 );
	m_outputLabel->Wrap( -1 );
	m_outputSizer->Add( m_outputLabel, 0, wxALIGN_CENTER_VERTICAL | wxALL, 5 );

	m_outputPicker = new wxDirPickerCtrl( this, wxID_ANY, wxEmptyString, _("Select a folder"), wxDefaultPosition, wxDefaultSize, wxDIRP_DIR_MUST_EXIST );
	m_outputSizer->Add( m_outputPicker, 1, wxEXPAND | wxALL, 5 );


	m_settingsSizer->Add( m_outputSizer, 0, wxEXPAND | wxALL, 5 );

	wxBoxSizer* m_languageSizer;
	m_languageSizer = new wxBoxSizer( wxHORIZONTAL );

	m_languageLabel = new wxStaticText( this, wxID_ANY, _("Language:"), wxDefaultPosition, wxDefaultSize, 0 );
	m_languageLabel->Wrap( -1 );
	m_languageSizer->Add( m_languageLabel, 0, wxALIGN_CENTER_VERTICAL | wxALL, 5 );

	wxArrayString m_languageChoiceChoices;
	m_languageChoice = new wxChoice( this, wxID_ANY, wxDefaultPosition, wxDefaultSize, m_languageChoiceChoices, 0 );
	m_languageChoice->SetSelection( 0 );
	m_languageSizer->Add( m_languageChoice, 1, wxEXPAND | wxALL, 5 );


	m_settingsSizer->Add( m_languageSizer, 0, wxEXPAND | wxALL, 5 );

	wxBoxSizer* m_limitSizer;
	m_limitSizer = new wxBoxSizer( wxHORIZONTAL );

	m_limitLabel = new wxStaticText( this, wxID_ANY, _("Search result limit:"), wxDefaultPosition, wxDefaultSize, 0 );
	m_limitLabel->Wrap( -1 );
	m_limitSizer->Add( m_limitLabel, 0, wxALIGN_CENTER_VERTICAL | wxALL, 5 );

	m_limitSpin = new wxSpinCtrl( this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, 0, 10, 0 );
	m_limitSizer->Add( m_limitSpin, 1, wxEXPAND | wxALL, 5 );


	m_settingsSizer->Add( m_limitSizer, 0, wxEXPAND | wxALL, 5 );

	m_showDeletedCheck = new wxCheckBox( this, wxID_ANY, _("Show deleted books"), wxDefaultPosition, wxDefaultSize, 0 );
	m_settingsSizer->Add( m_showDeletedCheck, 0, wxEXPAND | wxALL, 5 );

	wxBoxSizer* m_templateSizer;
	m_templateSizer = new wxBoxSizer( wxVERTICAL );

	m_templateLabel = new wxStaticText( this, wxID_ANY, _("File name template:"), wxDefaultPosition, wxDefaultSize, 0 );
	m_templateLabel->Wrap( -1 );
	m_templateSizer->Add( m_templateLabel, 0, wxEXPAND | wxALL, 5 );

	m_templateText = new wxTextCtrl( this, wxID_ANY, _("{author}-{title}-{libid}"), wxDefaultPosition, wxDefaultSize, 0 );
	m_templateSizer->Add( m_templateText, 0, wxEXPAND | wxALL, 5 );


	m_settingsSizer->Add( m_templateSizer, 0, wxEXPAND | wxALL, 5 );

	wxBoxSizer* m_variablesSizer;
	m_variablesSizer = new wxBoxSizer( wxVERTICAL );

	m_variablesLabel = new wxStaticText( this, wxID_ANY, _("Available variables:"), wxDefaultPosition, wxDefaultSize, 0 );
	m_variablesLabel->Wrap( -1 );
	m_variablesSizer->Add( m_variablesLabel, 0, wxEXPAND | wxALL, 5 );

	m_variablesList = new wxListBox( this, wxID_ANY, wxDefaultPosition, wxDefaultSize, 0, NULL, 0 );
	m_variablesList->SetMinSize( wxSize( 500,120 ) );

	m_variablesSizer->Add( m_variablesList, 1, wxEXPAND | wxALL, 5 );


	m_settingsSizer->Add( m_variablesSizer, 1, wxEXPAND | wxALL, 5 );

	m_previewLabel = new wxStaticText( this, wxID_ANY, _("Preview:"), wxDefaultPosition, wxDefaultSize, 0 );
	m_previewLabel->Wrap( -1 );
	m_settingsSizer->Add( m_previewLabel, 0, wxEXPAND | wxALL, 5 );

	wxBoxSizer* m_buttonsSizer;
	m_buttonsSizer = new wxBoxSizer( wxHORIZONTAL );

	m_okButton = new wxButton( this, wxID_OK, _("OK"), wxDefaultPosition, wxDefaultSize, 0 );
	m_buttonsSizer->Add( m_okButton, 0, wxALL, 5 );

	m_cancelButton = new wxButton( this, wxID_CANCEL, _("Cancel"), wxDefaultPosition, wxDefaultSize, 0 );
	m_buttonsSizer->Add( m_cancelButton, 0, wxALL, 5 );


	m_settingsSizer->Add( m_buttonsSizer, 0, wxALIGN_RIGHT | wxALL, 5 );


	this->SetSizer( m_settingsSizer );
	this->Layout();

	this->Centre( wxBOTH );
}

SettingsDialogBase::~SettingsDialogBase()
{
}
