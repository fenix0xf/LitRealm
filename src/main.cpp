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

    void thread_worker(size_t value)
    {
        std::print("Start thread_worker TID {}, value {}\n", std::this_thread::get_id(), value);
        std::this_thread::sleep_for(std::chrono::seconds(5));
        std::print("Stop thread_worker TID {}, value {}\n", std::this_thread::get_id(), value);
    }

    void inpx_load_test()
    {
        inpx_loader inpx_ldr{};

        books_loader& loader = inpx_ldr;

        auto collection = loader.load(g_test_inpx_file);

        if (!collection)
        {
            return;
        }

        tf::Executor executor;
        tf::Taskflow taskflow;


        // std::array<size_t, 20> array{10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150, 160, 170, 180, 190, 200};
        // taskflow.for_each(std::begin(array), std::end(array), thread_worker);

        taskflow.emplace([] static
        {
            thread_worker(0);
        });

        executor.run(taskflow).get();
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
