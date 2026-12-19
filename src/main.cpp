#include "pch.hpp"

#include "ui/Format.hpp"
#include "ui/I18n.hpp"
#include "ui/MainFrame.hpp"
#include "ui/Theme.hpp"

#include <wx/cmdline.h>
#include <wx/config.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>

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
                if (!freopen("NUL", "w", stdout))
                {
                    return;
                }
                (void)freopen("NUL", "w", stderr);
            }
            else
            {
                if (!freopen("CONOUT$", "w", stdout))
                {
                    return;
                }
                (void)freopen("CONOUT$", "w", stderr);
            }
        }
#endif

        setvbuf(stdout, nullptr, _IONBF, 0);
    }
}

class LitRealmApp : public wxApp
{
public:
    void OnInitCmdLine(wxCmdLineParser& parser) override
    {
        wxApp::OnInitCmdLine(parser);
        parser.AddParam("inpx file", wxCMD_LINE_VAL_STRING, wxCMD_LINE_PARAM_OPTIONAL);
    }

    bool OnCmdLineParsed(wxCmdLineParser& parser) override
    {
        if (!wxApp::OnCmdLineParsed(parser))
        {
            return false;
        }

        if (parser.GetParamCount() > 0)
        {
            m_inpx_path = parser.GetParam(0);
        }

        return true;
    }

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
            if (!wxApp::OnInit())
            {
                return false;
            }

            wxString language;
            wxString theme_key;
            if (wxConfigBase* config = wxConfigBase::Get())
            {
                config->Read("ui/language", &language);
                config->Read("ui/theme", &theme_key, "system");
            }

            ui::apply_app_appearance(ui::parse_theme_mode(theme_key.ToStdString(wxConvUTF8)));

            const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
            const auto       assets_dir = ui::to_fs_path(executable.GetPath()) / "assets";

            const std::string configured_language = language.ToStdString(wxConvUTF8);
            const auto        i18n                = ui::init_i18n({assets_dir / "i18n", configured_language});

            if (!configured_language.empty() && !i18n.app_catalog_loaded)
            {
                std::println("The translation catalog for \"{}\" did not load; the UI stays in English.", configured_language);
            }

            auto frame = new ui::MainFrame{};
            frame->Show();

            if (!m_inpx_path.empty())
            {
                frame->open_library(ui::to_fs_path(m_inpx_path));
            }
            else
            {
                frame->open_last_library();
            }
        }
        catch (const std::exception& e)
        {
            std::println("Unhandled exception: {}\nStacktrace: {}", e.what(), std::stacktrace::current());
            return false;
        }
        catch (...)
        {
            std::println("Unhandled unknown exception\nStacktrace: {}", std::stacktrace::current());
            return false;
        }

        return true;
    }

private:
    wxString m_inpx_path;
};

wxIMPLEMENT_APP(LitRealmApp);
