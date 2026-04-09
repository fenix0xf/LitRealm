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
        litrealm::inpx_loader   inpx_ldr{};
        litrealm::books_loader& loader = inpx_ldr;

        // keep the book collection to estimate RAM consumption
        static auto collection = loader.load(g_test_inpx_file);

        if (!collection)
        {
            std::println("Can not load inpx collection: {}", collection.error());
            return;
        }

        std::println("Inpx collection has been loaded: {} books in DB", collection->data.size());

        // test trigram rindex search
        auto result = collection->search("Стругацкий");

        std::println("Search result: {} books, books: {}", result.size(), result);
    }
}

namespace detail
{
    void attach_console()
    {
#ifdef _WIN32
        if (!IsDebuggerPresent())
        {
            // Disable console output in case the parent process has no output tty, or it's the FAR Manager
            if (!AttachConsole(ATTACH_PARENT_PROCESS) || std::getenv("FARHOME"))
            {
                freopen("NUL", "w", stdout);
                freopen("NUL", "w", stderr);
            }
            else
            {
                freopen("CONOUT$", "w", stdout);
                freopen("CONOUT$", "w", stderr);
            }
        }
#else
        if (!isatty(STDOUT_FILENO))
        {
            freopen("/dev/null", "w", stdout);
        }
#endif

        setvbuf(stdout, nullptr, _IONBF, 0);
    }
}

class LitRealmApp : public wxApp
{
public:
    bool OnExceptionInMainLoop() override
    {
        try
        {
            throw;
        }
        catch (const std::exception& e)
        {
            std::println("Exception in main loop: {}\nStacktrace: {}", e.what(), std::stacktrace::current());
        }
        catch (...)
        {
            std::println("Unknown exception in main loop\nStacktrace: {}", std::stacktrace::current());
        }
        return false;
    }

    void OnUnhandledException() override
    {
        try
        {
            throw;
        }
        catch (const std::exception& e)
        {
            std::println("Unhandled exception: {}\nStacktrace: {}", e.what(), std::stacktrace::current());
        }
        catch (...)
        {
            std::println("Unhandled unknown exception\nStacktrace: {}", std::stacktrace::current());
        }
    }

    bool OnInit() override
    {
        try
        {
            detail::attach_console();

            // for test only
            features_test::inpx_load_test();

            wxInitAllImageHandlers();
            wxApp::OnInit();
            auto frame = new ui::LitRealmFrame{};
            frame->Show();
        }
        catch (const std::exception& e)
        {
            std::println("Unhandled exception: {}\nStacktrace: {}", e.what(), std::stacktrace::current());
        }
        catch (...)
        {
            std::println("Unhandled unknown exception\nStacktrace: {}", std::stacktrace::current());
        }

        return true;
    }
};

wxIMPLEMENT_APP(LitRealmApp);
