#include "pch.hpp"

#include "ui/LitRealmFrame.hpp"
#include "inpx_loader.h"

#ifdef _WIN32
constexpr auto g_test_inpx_file = R"(C:\books\library\library.inpx)"sv;
#elifdef __linux__
constexpr auto g_test_inpx_file = "/home/user/books/library/library.inpx"sv;
#else
#error Unsupported platform: define g_test_inpx_file for this OS.
#endif

class LitRealmApp : public wxApp
{
public:
    bool OnInit() override
    {
        InpxLoader         inpx_loader;
        LibraryIndex       inpx_index;
        InpxCollectionInfo inpx_info;
        inpx_loader.Load(std::string{g_test_inpx_file}, inpx_index, inpx_info);

        wxInitAllImageHandlers();
        wxApp::OnInit();
        const auto frame = new ui::LitRealmFrame{};
        frame->Show();
        return true;
    }
};

wxIMPLEMENT_APP(LitRealmApp);
