#include "pch.hpp"

#include "ui/I18n.hpp"
#include "ui/LitRealmFrame.hpp"

#include <wx/config.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>

namespace detail
{
    std::filesystem::path to_fs_path(const wxString& text)
    {
#ifdef _WIN32
        return std::filesystem::path{text.ToStdWstring()};
#else
        return std::filesystem::path{text.ToStdString(wxConvUTF8)};
#endif
    }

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

            SetAppName("LitRealm");
            SetVendorName("LitRealm");

            wxInitAllImageHandlers();
            wxApp::OnInit();

            wxString language;
            if (wxConfigBase* config = wxConfigBase::Get())
            {
                config->Read("ui/language", &language);
            }

            const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
            const auto       assets_dir = detail::to_fs_path(executable.GetPath()) / "assets";

            ui::init_i18n({assets_dir / "i18n", language.ToStdString()});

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
