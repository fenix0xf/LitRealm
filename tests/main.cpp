#include "pch.hpp"

#include "test_framework.hpp"

int main(int argc, char** argv)
{
    if (argc >= 3 && std::string_view{argv[1]} == "--run")
    {
        return tests::run_one(argv[2]) == 0 ? 0 : 1;
    }

    const std::string exe = std::filesystem::absolute(argv[0]).string();

    int failed = 0;

    for (const auto& test : tests::all_tests())
    {
#ifdef _WIN32
        // cmd.exe strips the first/last quote when the command starts with one, so wrap the whole line once more.
        const std::string command = std::format("\"\"{}\" --run \"{}\"\"", exe, test.name);
#else
        const std::string command = std::format("\"{}\" --run \"{}\"", exe, test.name);
#endif

        const int result = std::system(command.c_str());

        if (result == 0)
        {
            std::println("[PASS] {}\n", test.name);
        }
        else
        {
            ++failed;
            std::println("[FAIL] {} (exit code {})\n", test.name, result);
        }
    }

    if (failed == 0)
    {
        std::println("All {} test(s) passed", tests::all_tests().size());
    }
    else
    {
        std::println("{} of {} test(s) failed", failed, tests::all_tests().size());
    }

    return failed == 0 ? 0 : 1;
}
