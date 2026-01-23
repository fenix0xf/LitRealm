#include "pch.hpp"

#include "ui/LitRealmFrame.hpp"

class LitRealmApp : public wxApp
{
public:
    bool OnInit() override
    {
        wxInitAllImageHandlers();
        wxApp::OnInit();
        const auto frame = new ui::LitRealmFrame{};
        frame->Show();
        return true;
    }
};

wxIMPLEMENT_APP(LitRealmApp);
