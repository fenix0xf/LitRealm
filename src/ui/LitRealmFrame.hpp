#pragma once

#include "pch.hpp"
#include "gen/LitRealmFrames.h"
#include "assets/assets.hpp"

namespace ui
{
    class LitRealmFrame : public gen::LitRealmFrameBase
    {
    public:
        LitRealmFrame() : LitRealmFrameBase{nullptr}
        {
            m_splitter1->Disconnect(wxEVT_IDLE, wxIdleEventHandler(LitRealmFrameBase::m_splitter1OnIdle));
            wxPersistentRegisterAndRestore(this, "LitRealmFrame");
            wxPersistentRegisterAndRestore(m_splitter1, "LitRealmFrameSplitter");

            wxMemoryInputStream stream(assets::g_app_ico, assets::g_app_ico_size);

            if (const wxImage image{stream, wxBITMAP_TYPE_PNG}; image.IsOk())
            {
                wxIcon icon;
                icon.CopyFromBitmap(image);

                if (icon.IsOk())
                {
                    SetIcon(icon);
                }
            }
        }

        void OnOKButtonClick(wxCommandEvent& event) override
        {
            wxMessageBox("OK button clicked!", "Information", wxOK | wxICON_INFORMATION, this);
        }
    };
}
