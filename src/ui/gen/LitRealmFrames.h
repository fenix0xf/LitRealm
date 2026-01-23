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
#include <wx/panel.h>
#include <wx/gdicmn.h>
#include <wx/font.h>
#include <wx/colour.h>
#include <wx/settings.h>
#include <wx/string.h>
#include <wx/sizer.h>
#include <wx/button.h>
#include <wx/splitter.h>
#include <wx/frame.h>

///////////////////////////////////////////////////////////////////////////

namespace ui
{
	namespace gen
	{
		///////////////////////////////////////////////////////////////////////////////
		/// Class LitRealmFrameBase
		///////////////////////////////////////////////////////////////////////////////
		class LitRealmFrameBase : public wxFrame
		{
			private:

			protected:
				wxSplitterWindow* m_splitter1;
				wxPanel* m_panel3;
				wxPanel* m_panel4;
				wxStdDialogButtonSizer* m_sdbSizer3;
				wxButton* m_sdbSizer3OK;
				wxButton* m_sdbSizer3Cancel;

				// Virtual event handlers, override them in your derived class
				virtual void OnOKButtonClick( wxCommandEvent& event ) = 0;


			public:

				LitRealmFrameBase( wxWindow* parent, wxWindowID id = wxID_ANY, const wxString& title = _("Lit Realm"), const wxPoint& pos = wxDefaultPosition, const wxSize& size = wxSize( 800,500 ), long style = wxDEFAULT_FRAME_STYLE|wxTAB_TRAVERSAL );

				~LitRealmFrameBase();

				void m_splitter1OnIdle( wxIdleEvent& )
				{
					m_splitter1->SetSashPosition( 184 );
					m_splitter1->Disconnect( wxEVT_IDLE, wxIdleEventHandler( LitRealmFrameBase::m_splitter1OnIdle ), NULL, this );
				}

		};

		///////////////////////////////////////////////////////////////////////////////
		/// Class MyFrame2
		///////////////////////////////////////////////////////////////////////////////
		class MyFrame2 : public wxFrame
		{
			private:

			protected:

			public:

				MyFrame2( wxWindow* parent, wxWindowID id = wxID_ANY, const wxString& title = wxEmptyString, const wxPoint& pos = wxDefaultPosition, const wxSize& size = wxSize( 500,300 ), long style = wxDEFAULT_FRAME_STYLE|wxTAB_TRAVERSAL );

				~MyFrame2();

		};

	} // namespace gen
} // namespace ui

