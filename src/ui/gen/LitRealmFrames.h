///////////////////////////////////////////////////////////////////////////
// C++ code generated with wxFormBuilder (version 4.2.1-0-g80c4cb6)
// http://www.wxformbuilder.org/
//
// PLEASE DO *NOT* EDIT THIS FILE!
///////////////////////////////////////////////////////////////////////////

#pragma once

#include <wx/artprov.h>
#include <wx/xrc/xmlres.h>
#include <wx/intl.h>
#include <wx/string.h>
#include <wx/bitmap.h>
#include <wx/image.h>
#include <wx/icon.h>
#include <wx/menu.h>
#include <wx/gdicmn.h>
#include <wx/font.h>
#include <wx/colour.h>
#include <wx/settings.h>
#include <wx/toolbar.h>
#include <wx/srchctrl.h>
#include <wx/stattext.h>
#include <wx/sizer.h>
#include <wx/panel.h>
#include <wx/html/htmlwin.h>
#include <wx/button.h>
#include <wx/splitter.h>
#include <wx/statusbr.h>
#include <wx/frame.h>
#include <wx/filepicker.h>
#include <wx/choice.h>
#include <wx/spinctrl.h>
#include <wx/checkbox.h>
#include <wx/textctrl.h>
#include <wx/listbox.h>
#include <wx/dialog.h>

///////////////////////////////////////////////////////////////////////////

namespace ui
{
	namespace gen
	{
		///////////////////////////////////////////////////////////////////////////////
		/// Class MainFrameBase
		///////////////////////////////////////////////////////////////////////////////
		class MainFrameBase : public wxFrame
		{
			private:

			protected:
				enum
				{
					ID_SETTINGS = 0,
					ID_SHOW_DELETED,
					ID_FILTER_ACTIVE,
					ID_FILTER_ALL,
					ID_FILTER_DELETED,
					ID_SAVE_BOOK,
				};

				wxMenuBar* m_menuBar;
				wxMenu* m_fileMenu;
				wxMenu* m_viewMenu;
				wxMenu* m_helpMenu;
				wxToolBar* m_toolBar;
				wxToolBarToolBase* m_toolOpen;
				wxToolBarToolBase* m_toolSave;
				wxToolBarToolBase* m_toolSettings;
				wxToolBarToolBase* m_toolShowDeleted;
				wxPanel* m_searchPanel;
				wxSearchCtrl* m_searchCtrl;
				wxStaticText* m_resultLabel;
				wxSplitterWindow* m_splitter;
				wxPanel* m_listPanel;
				wxPanel* m_detailsPanel;
				wxPanel* m_coverPanel;
				wxHtmlWindow* m_details;
				wxButton* m_saveButton;
				wxStatusBar* m_statusBar;

			public:

				MainFrameBase( wxWindow* parent, wxWindowID id = wxID_ANY, const wxString& title = _("LitRealm"), const wxPoint& pos = wxDefaultPosition, const wxSize& size = wxSize( 1100,700 ), long style = wxDEFAULT_FRAME_STYLE|wxTAB_TRAVERSAL );

				~MainFrameBase();

				void m_splitterOnIdle( wxIdleEvent& )
				{
					m_splitter->SetSashPosition( 760 );
					m_splitter->Disconnect( wxEVT_IDLE, wxIdleEventHandler( MainFrameBase::m_splitterOnIdle ), NULL, this );
				}

		};

		///////////////////////////////////////////////////////////////////////////////
		/// Class SettingsDialogBase
		///////////////////////////////////////////////////////////////////////////////
		class SettingsDialogBase : public wxDialog
		{
			private:

			protected:
				wxStaticText* m_inpxLabel;
				wxFilePickerCtrl* m_inpxPicker;
				wxStaticText* m_outputLabel;
				wxDirPickerCtrl* m_outputPicker;
				wxStaticText* m_languageLabel;
				wxChoice* m_languageChoice;
				wxStaticText* m_limitLabel;
				wxSpinCtrl* m_limitSpin;
				wxCheckBox* m_showDeletedCheck;
				wxStaticText* m_templateLabel;
				wxTextCtrl* m_templateText;
				wxStaticText* m_variablesLabel;
				wxListBox* m_variablesList;
				wxStaticText* m_previewLabel;
				wxButton* m_okButton;
				wxButton* m_cancelButton;

			public:

				SettingsDialogBase( wxWindow* parent, wxWindowID id = wxID_ANY, const wxString& title = _("Settings"), const wxPoint& pos = wxDefaultPosition, const wxSize& size = wxSize( 760,700 ), long style = wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER );

				~SettingsDialogBase();

		};

	} // namespace gen
} // namespace ui

