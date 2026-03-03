#include "pch.hpp"

#include "ui/LitRealmFrame.hpp"

#include "books_common.hpp"
#include "books_loader.hpp"
#include "inpx/inpx_loader.hpp"

namespace features_test
{
#ifdef _WIN32
    constexpr auto g_test_inpx_file = R"(C:\books\library\library.inpx)"sv;
#elifdef __linux__
    constexpr auto g_test_inpx_file = "/home/user/books/library/library.inpx"sv;
#endif

    void inpx_load_test()
    {
        constexpr auto inpx_test_line =
            "Стругацкий,Аркадий,Натанович:Стругацкий,Борис,Натанович:Бондаренко,Светлана,:sf:nonf_publicism:От «Отеля…» до «За миллиард лет…»17294922285231729491fb22009-11-15ru5"sv;

        book_collection c;

        inpx_loader::inp_parse_line(c, inpx_test_line);

        inpx_loader inpx_ldr{};

        books_loader& loader = inpx_ldr;

        auto collection = loader.load(g_test_inpx_file);

        if (!collection)
        {
            std::println("Can not load inpx collection: {}", collection.error());
            return;
        }
    }
}

namespace detail
{
    void stdout_buffering_off()
    {
        setvbuf(stdout, nullptr, _IONBF, 0);
    }
}

class LitRealmApp : public wxApp
{
public:
    bool OnInit() override
    {
        detail::stdout_buffering_off();

        // for test only
        features_test::inpx_load_test();

        wxInitAllImageHandlers();
        wxApp::OnInit();
        auto frame = new ui::LitRealmFrame{};
        frame->Show();
        return true;
    }
};

wxIMPLEMENT_APP(LitRealmApp);
