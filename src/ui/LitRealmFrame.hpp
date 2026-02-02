#pragma once

#include "pch.hpp"
#include "gen/LitRealmFrames.h"

namespace ui
{
    class LitRealmFrame : public gen::LitRealmFrameBase
    {
    public:
        LitRealmFrame() : LitRealmFrameBase{nullptr}
        {
            // m_splitter1->Disconnect(wxEVT_IDLE, wxIdleEventHandler(LitRealmFrameBase::m_splitter1OnIdle));
            wxPersistentRegisterAndRestore(this, "LitRealmFrame");
            // wxPersistentRegisterAndRestore(m_splitter1, "LitRealmFrameSplitter");

            wxIcon icon{"assets/LitRealm.ico", wxBITMAP_TYPE_ANY};
            SetIcon(icon);
        }

        // void OnOKButtonClick(wxCommandEvent& event) override
        // {
        //     wxMessageBox("OK button clicked!", "Information", wxOK | wxICON_INFORMATION, this);
        // }
    };
}
