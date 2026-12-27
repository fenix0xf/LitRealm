#include "pch.hpp"

#include "version.h"

#include "inpx/index_cache.hpp"
#include "inpx/inpx_loader.hpp"
#include "opds/opds_server.hpp"
#include "opds/socket_platform.hpp"
#include "ui/AppPaths.hpp"
#include "ui/Format.hpp"
#include "ui/Genres.hpp"
#include "ui/I18n.hpp"
#include "ui/MainFrame.hpp"
#include "ui/Theme.hpp"
#include "user_library.hpp"

#include <wx/cmdline.h>
#include <wx/config.h>
#include <wx/filename.h>
#include <wx/init.h>
#include <wx/stdpaths.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <thread>

#ifdef _WIN32
    #include <shellapi.h>
#endif

namespace detail
{
    std::atomic<bool> g_headless_stop{false};

#ifdef _WIN32
    BOOL WINAPI headless_console_handler(DWORD)
    {
        g_headless_stop.store(true, std::memory_order_relaxed);
        return TRUE;
    }
#else
    void headless_signal_handler(int)
    {
        g_headless_stop.store(true, std::memory_order_relaxed);
    }
#endif

    void attach_console()
    {
#ifdef _WIN32
        if (!IsDebuggerPresent())
        {
            // Preserve redirected stdout/stderr (e.g. `LitRealm --headless-opds ... > opds.log`).
            const DWORD out_type = ::GetFileType(::GetStdHandle(STD_OUTPUT_HANDLE));
            const bool  redirected = (out_type == FILE_TYPE_DISK || out_type == FILE_TYPE_PIPE);
            if (!redirected)
            {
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
        }
#endif

        setvbuf(stdout, nullptr, _IONBF, 0);
    }

    std::string program_display_name(const std::vector<std::string>& args)
    {
        if (args.empty() || args.front().empty())
        {
            return "LitRealm";
        }
        const auto name = litrealm::path_from_utf8(args.front()).filename();
        return name.empty() ? std::string{"LitRealm"} : litrealm::path_to_utf8(name);
    }

    int run_headless_opds(const litrealm::opds::headless_options& opts, const std::string_view prog)
    {
        attach_console();
        if (!opts.error.empty())
        {
            std::println(stderr, "Error: {}\nRun '{} --help' for usage.", opts.error, prog);
            return 2;
        }
        if (opts.inpx_path.empty())
        {
            std::println(stderr,
                         "Usage: {} --headless-opds <library.inpx> [--opds-host 0.0.0.0] [--opds-port 8085] [--opds-user u --opds-pass p]\n"
                         "Run '{} --help' for full details.",
                         prog,
                         prog);
            return 2;
        }

        // Initialize wxBase console app BEFORE wxInitializer so Linux runs with zero GTK/DISPLAY/WAYLAND_DISPLAY.
        wxApp::SetInstance(new wxAppConsole);
        wxInitializer initializer;
        if (!initializer.IsOk())
        {
            std::println(stderr, "Failed to initialize wxBase console runtime.");
            return 1;
        }
        wxTheApp->SetAppName("LitRealm");
        wxTheApp->SetVendorName("LitRealm");

        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        const auto       exe_dir = ui::to_fs_path(executable.GetPath());
        const auto&      paths   = ui::init_app_paths(exe_dir);
        ui::init_app_config(paths);

        wxString language;
        if (wxConfigBase* config = wxConfigBase::Get())
        {
            config->Read("ui/language", &language);
        }
        (void)ui::init_i18n({ui::resolve_assets_dir(exe_dir) / "i18n", language.ToStdString(wxConvUTF8)});

        std::error_code ec;
        auto            abs_path = std::filesystem::absolute(opts.inpx_path, ec);
        const auto      inpx     = ec ? opts.inpx_path : std::move(abs_path);
        if (!std::filesystem::is_regular_file(inpx, ec))
        {
            std::println(stderr, "Library file not found: {}", litrealm::path_to_utf8(inpx));
            return 1;
        }

        const auto cache_path = litrealm::index_cache_path(inpx, paths.cache_dir);
        auto       loaded     = litrealm::load_index_cache(inpx, cache_path);
        const bool from_cache = loaded.has_value();
        if (!loaded)
        {
            litrealm::inpx_loader loader;
            loaded = loader.load(inpx);
        }
        if (!loaded)
        {
            std::println(stderr, "Failed to load library: {}", loaded.error());
            return 1;
        }

        auto col          = std::make_shared<litrealm::book_collection>(std::move(*loaded));
        if (!from_cache && !cache_path.empty())
        {
            if (const auto saved = litrealm::save_index_cache(*col, cache_path); !saved)
            {
                std::println(stderr, "Index cache save skipped/failed: {}", saved.error());
            }
        }
        auto genre_labels = std::make_shared<const ui::genre_label_map>(ui::build_localized_genre_map());

        std::shared_ptr<const litrealm::user_library_view> user_view;
        if (auto ustore = litrealm::user_library_store::load(paths.data_dir / "user_library.json"))
        {
            const auto key = litrealm::user_library_store::make_collection_key(col->collection_name, inpx);
            user_view      = ustore->build_view(key, *col, 1);
        }

        litrealm::opds::opds_server server;
        server.set_library_sync(col, genre_labels);
        if (user_view)
        {
            server.set_user_library(user_view);
        }

        litrealm::opds::opds_config cfg;
        cfg.bind_host = opts.host;
        cfg.port      = opts.port;
        cfg.username  = opts.user;
        cfg.password  = opts.pass;

        const auto bound = server.start(cfg);
        if (!bound)
        {
            std::println(stderr, "Failed to start OPDS server: {}", bound.error());
            return 1;
        }

        g_headless_stop.store(false, std::memory_order_relaxed);
#ifdef _WIN32
        ::SetConsoleCtrlHandler(headless_console_handler, TRUE);
#else
        std::signal(SIGINT, headless_signal_handler);
        std::signal(SIGTERM, headless_signal_handler);
#endif

        const auto        ips          = litrealm::opds::enumerate_lan_ipv4();
        const bool        wildcard     = opts.host.empty() || opts.host == "0.0.0.0" || opts.host == "*";
        const std::string display_host = wildcard ? ips.front() : opts.host;
        std::println("LitRealm headless OPDS listening on http://{}:{}/opds ({} books)",
                     display_host,
                     *bound,
                     col->data.size());
        std::fflush(stdout);

        while (!g_headless_stop.load(std::memory_order_relaxed))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds{100});
        }

        server.stop();
        std::println("LitRealm headless OPDS stopped.");
        return 0;
    }

    std::optional<int> handle_early_cli(const std::vector<std::string>& args)
    {
        const auto        opts = litrealm::opds::parse_headless_args(args);
        const std::string prog = program_display_name(args);

        if (opts.show_help)
        {
            attach_console();
            std::print("{}", litrealm::opds::format_cli_help(prog, LITREALM_VERSION, LITREALM_GIT_REVISION));
            std::fflush(stdout);
            return 0;
        }

        if (opts.show_version)
        {
            attach_console();
            std::println("LitRealm {} ({})", LITREALM_VERSION, LITREALM_GIT_REVISION);
            std::fflush(stdout);
            return 0;
        }

        if (opts.enabled || !opts.error.empty())
        {
            return run_headless_opds(opts, prog);
        }

        return std::nullopt;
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

            const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
            const auto       exe_dir = ui::to_fs_path(executable.GetPath());
            const auto&      paths   = ui::init_app_paths(exe_dir);
            ui::init_app_config(paths);

            wxString language;
            wxString theme_key;
            if (wxConfigBase* config = wxConfigBase::Get())
            {
                config->Read("ui/language", &language);
                config->Read("ui/theme", &theme_key, "system");
            }

            ui::apply_app_appearance(ui::parse_theme_mode(theme_key.ToStdString(wxConvUTF8)));

            const auto        assets_dir          = ui::resolve_assets_dir(exe_dir);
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

wxIMPLEMENT_APP_NO_MAIN(LitRealmApp);

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    int                      wargc = 0;
    std::vector<std::string> args;
    if (LPWSTR* wargv = ::CommandLineToArgvW(::GetCommandLineW(), &wargc))
    {
        args.reserve(static_cast<size_t>(wargc));
        for (int i = 0; i < wargc; ++i)
        {
            const std::wstring ws{wargv[i]};
            const int          n = ::WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
            std::string        u8(static_cast<size_t>(std::max(0, n)), '\0');
            if (n > 0)
            {
                ::WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), u8.data(), n, nullptr, nullptr);
            }
            args.push_back(std::move(u8));
        }
        ::LocalFree(wargv);
    }

    if (const auto rc = detail::handle_early_cli(args))
    {
        return *rc;
    }

    return wxEntry(hInstance, hPrevInstance, lpCmdLine, nCmdShow);
}
#else
int main(int argc, char** argv)
{
    std::vector<std::string> args;
    args.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i)
    {
        args.emplace_back(argv[i] ? argv[i] : "");
    }

    if (const auto rc = detail::handle_early_cli(args))
    {
        return *rc;
    }

    return wxEntry(argc, argv);
}
#endif
