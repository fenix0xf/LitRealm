#include "pch.hpp"

#include "test_framework.hpp"

#ifndef _WIN32
#include <sys/wait.h>
#endif

namespace
{
    // A skipped test reports exit code 77, the usual convention; anything else that is not zero is a
    // failure, and a shell error such as 126 or 127 can not be mistaken for a skip.
    int child_exit_code(const int result)
    {
#ifdef _WIN32
        return result;
#else
        return WIFEXITED(result) ? WEXITSTATUS(result) : 1;
#endif
    }
}

int main(int argc, char** argv)
{
    if (argc >= 3 && std::string_view{argv[1]} == "--run")
    {
        return tests::run_one(argv[2]);
    }

    const std::string exe = std::filesystem::absolute(argv[0]).string();

    int failed  = 0;
    int skipped = 0;

    for (const auto& test : tests::all_tests())
    {
#ifdef _WIN32
        // cmd.exe strips the first/last quote when the command starts with one, so wrap the whole line once more.
        const std::string command = std::format("\"\"{}\" --run \"{}\"\"", exe, test.name);
#else
        const std::string command = std::format("\"{}\" --run \"{}\"", exe, test.name);
#endif

        const int code = child_exit_code(std::system(command.c_str()));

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
