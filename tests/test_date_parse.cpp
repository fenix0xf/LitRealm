#include "pch.hpp"

#include "test_framework.hpp"

#include "books_common.hpp"

namespace
{
    using litrealm::detail::parse_iso_date_error;
    using litrealm::detail::parse_iso_date_fast;

    tests::test_adder date_valid{"date.valid", []
    {
        const auto parsed = parse_iso_date_fast("2008-07-05");

        tests::expect(parsed.has_value(), "2008-07-05 must parse");

        if (parsed)
        {
            const auto ymd = std::chrono::year_month_day{*parsed};

            tests::expect(int(ymd.year()) == 2008, "year == 2008");
            tests::expect(unsigned(ymd.month()) == 7, "month == 7");
            tests::expect(unsigned(ymd.day()) == 5, "day == 5");
        }
    }};

    tests::test_adder date_leap{"date.leap", []
    {
        tests::expect(parse_iso_date_fast("2008-02-29").has_value(), "2008-02-29 is valid (leap)");
        tests::expect(parse_iso_date_fast("2007-02-29").error() == parse_iso_date_error::invalid_date, "2007-02-29 is invalid");
    }};

    tests::test_adder date_invalid_format{"date.invalid_format", []
    {
        tests::expect(parse_iso_date_fast("").error() == parse_iso_date_error::invalid_format, "empty string");
        tests::expect(parse_iso_date_fast("2008/07/05").error() == parse_iso_date_error::invalid_format, "slash separators");
        tests::expect(parse_iso_date_fast("2008-7-05").error() == parse_iso_date_error::invalid_format, "short string");
        tests::expect(parse_iso_date_fast("abcd-07-05").error() == parse_iso_date_error::invalid_format, "non digits");
        tests::expect(parse_iso_date_fast("2008-07-05 ").error() == parse_iso_date_error::invalid_format, "trailing char");
    }};

    tests::test_adder date_invalid_date{"date.invalid_date", []
    {
        tests::expect(parse_iso_date_fast("2008-13-05").error() == parse_iso_date_error::invalid_date, "month 13");
        tests::expect(parse_iso_date_fast("2008-00-10").error() == parse_iso_date_error::invalid_date, "month 0");
        tests::expect(parse_iso_date_fast("2008-02-30").error() == parse_iso_date_error::invalid_date, "february 30");
        tests::expect(parse_iso_date_fast("2008-04-31").error() == parse_iso_date_error::invalid_date, "april 31");
    }};
}
