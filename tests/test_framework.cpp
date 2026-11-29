#include "pch.hpp"

#include "test_framework.hpp"

namespace tests
{
    namespace
    {
        std::vector<test_case>& registry()
        {
            static std::vector<test_case> cases;
            return cases;
        }

        int& failure_counter()
        {
            static int count{};
            return count;
        }

        bool& skip_flag()
        {
            static bool skipped{};
            return skipped;
        }
    }

    test_adder::test_adder(std::string name, test_function function)
    {
        registry().push_back(test_case{std::move(name), function});
    }

    void expect(bool condition, std::string_view message, std::source_location location)
    {
        if (!condition)
        {
            ++failure_counter();
            std::println("    [FAIL] {}:{}: {}", location.file_name(), location.line(), message);
        }
    }

    void note(std::string_view message)
    {
        std::println("    [note] {}", message);
    }

    void skip(std::string_view message)
    {
        skip_flag() = true;
        std::println("    [skip] {}", message);
    }

    const std::vector<test_case>& all_tests()
    {
        return registry();
    }

    int run_one(std::string_view name)
    {
        for (const auto& test : registry())
        {
            if (test.name != name)
            {
                continue;
            }

            failure_counter() = 0;
            skip_flag()      = false;

            try
            {
                test.function();
            }
            catch (const std::exception& e)
            {
                ++failure_counter();
                std::println("    [FAIL] unhandled exception: {}", e.what());
            }
            catch (...)
            {
                ++failure_counter();
                std::println("    [FAIL] unhandled unknown exception");
            }

            if (failure_counter() > 0)
            {
                return 1;
            }

            return skip_flag() ? 77 : 0;
        }

        std::println("    [FAIL] unknown test: {}", name);
        return 1;
    }
}
