#include "pch.hpp"

#include "test_framework.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#endif

namespace
{
#ifdef _WIN32
    std::wstring current_executable_path()
    {
        constexpr std::size_t max_win32_path = 32768;
        std::wstring          path(MAX_PATH, L'\0');
        for (;;)
        {
            const DWORD copied = ::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (copied == 0)
            {
                return {};
            }
            if (copied < path.size())
            {
                path.resize(copied);
                return path;
            }
            if (path.size() >= max_win32_path)
            {
                return {};
            }
            path.resize(std::min(path.size() * 2, max_win32_path));
        }
    }

    std::wstring utf8_to_wide(const std::string_view input)
    {
        if (input.empty())
        {
            return {};
        }
        const int needed = ::MultiByteToWideChar(
            CP_UTF8, 0, input.data(), static_cast<int>(input.size()), nullptr, 0);
        if (needed <= 0)
        {
            return {};
        }
        std::wstring wide(static_cast<std::size_t>(needed), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, input.data(), static_cast<int>(input.size()), wide.data(), needed);
        return wide;
    }

    int run_child_test(const std::wstring& exe, const std::string_view test_name)
    {
        if (exe.empty())
        {
            return 1;
        }

        const std::wstring wide_name = utf8_to_wide(test_name);
        if (!test_name.empty() && wide_name.empty())
        {
            return 1;
        }

        std::wstring cmdline = L"\"" + exe + L"\" --run \"" + wide_name + L"\"";

        STARTUPINFOW        si{};
        PROCESS_INFORMATION pi{};
        si.cb = sizeof(si);

        if (!::CreateProcessW(exe.c_str(), cmdline.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi))
        {
            return 1;
        }

        ::WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD exit_code = 1;
        ::GetExitCodeProcess(pi.hProcess, &exit_code);
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);

        return static_cast<int>(exit_code);
    }
#else
    // A skipped test reports exit code 77, the usual convention; anything else that is not zero is a
    // failure, and a shell error such as 126 or 127 can not be mistaken for a skip.
    int run_child_test(const std::string& exe, const std::string_view test_name)
    {
        const std::string command = std::format("\"{}\" --run \"{}\"", exe, test_name);
        const int         result  = std::system(command.c_str());
        return WIFEXITED(result) ? WEXITSTATUS(result) : 1;
    }
#endif
}

int main(int argc, char** argv)
{
    if (argc >= 3 && std::string_view{argv[1]} == "--run")
    {
        return tests::run_one(argv[2]);
    }

#ifdef _WIN32
    const auto exe = current_executable_path();
#else
    const std::string exe = std::filesystem::absolute(argv[0]).string();
#endif

    int failed  = 0;
    int skipped = 0;

    for (const auto& test : tests::all_tests())
    {
        std::fflush(stdout);
        const int code = run_child_test(exe, test.name);

        if (code == 0)
        {
            std::println("[PASS] {}\n", test.name);
        }
        else if (code == 77)
        {
            ++skipped;
            std::println("[SKIP] {}\n", test.name);
        }
        else
        {
            ++failed;
            std::println("[FAIL] {} (exit code {})\n", test.name, code);
        }
    }

    if (failed != 0)
    {
        std::println("{} of {} test(s) failed", failed, tests::all_tests().size());
    }
    else if (skipped != 0)
    {
        std::println("All {} test(s) passed, {} skipped", tests::all_tests().size() - skipped, skipped);
    }
    else
    {
        std::println("All {} test(s) passed", tests::all_tests().size());
    }

    return failed == 0 ? 0 : 1;
}
