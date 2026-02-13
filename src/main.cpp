#include "pch.hpp"

#include "ui/LitRealmFrame.hpp"

#ifdef _WIN32
constexpr auto g_test_inpx_file = R"(C:\books\library\library.inpx)"sv;
#elifdef __linux__
constexpr auto g_test_inpx_file = "/home/user/books/library/library.inpx"sv;
#else
#error Unsupported platform: define g_test_inpx_file for this OS.
#endif

static void inpx_load_test()
{
}

class LitRealmApp : public wxApp
{
public:
    bool OnInit() override
    {
        inpx_load_test();

        wxInitAllImageHandlers();
        wxApp::OnInit();
        const auto frame = new ui::LitRealmFrame{};
        frame->Show();
        return true;
    }
};

wxIMPLEMENT_APP(LitRealmApp);
