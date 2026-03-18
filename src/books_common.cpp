#include "pch.hpp"

#include "books_common.hpp"

namespace litrealm::detail
{
    std::expected<std::chrono::sys_days, parse_iso_date_error> parse_iso_date_fast(std::string_view s) noexcept
    {
        using namespace std::chrono;

        if (s.size() != 10 || s[4] != '-' || s[7] != '-') [[unlikely]]
        {
            return std::unexpected(parse_iso_date_error::invalid_format);
        }

        auto p = s.data();

        auto d0 = p[0] - '0';
        auto d1 = p[1] - '0';
        auto d2 = p[2] - '0';
        auto d3 = p[3] - '0';
        auto d5 = p[5] - '0';
        auto d6 = p[6] - '0';
        auto d8 = p[8] - '0';
        auto d9 = p[9] - '0';

        if ((unsigned(d0) > 9) || (unsigned(d1) > 9) || (unsigned(d2) > 9) || (unsigned(d3) > 9) || (unsigned(d5) > 9) || (unsigned(d6) > 9)
            || (unsigned(d8) > 9) || (unsigned(d9) > 9)) [[unlikely]]
        {
            return std::unexpected(parse_iso_date_error::invalid_format);
        }

        int      year  = d0 * 1000 + d1 * 100 + d2 * 10 + d3;
        unsigned month = d5 * 10 + d6;
        unsigned day   = d8 * 10 + d9;

        year_month_day ymd{std::chrono::year{year}, std::chrono::month{month}, std::chrono::day{day}};

        if (!ymd.ok()) [[unlikely]]
        {
            return std::unexpected(parse_iso_date_error::invalid_date);
        }

        return sys_days{ymd};
    }

    std::expected<std::string, std::string> normalize_utf8_fast(std::string_view s) noexcept
    {
        //todo: to implement
        if (s.empty()) [[unlikely]]
        {
            return {};
        }

        return {};
    }
}
