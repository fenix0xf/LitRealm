#pragma once

#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace tests
{
    using test_function = void (*)();

    struct test_case
    {
        std::string   name;
        test_function function;
    };

    struct test_adder
    {
        test_adder(std::string name, test_function function);
    };

    void expect(bool condition, std::string_view message, std::source_location location = std::source_location::current());
    void note(std::string_view message);

    // Marks the test as skipped: the runner reports it separately instead of counting it as passed.
    void skip(std::string_view message);

    [[nodiscard]] const std::vector<test_case>& all_tests();
    [[nodiscard]] int                           run_one(std::string_view name);
}
