#pragma once

#include "pch.hpp"

namespace detail
{
    inline constexpr std::array g_genres{
        "sf_history"sv, "sf_action"sv, "sf_epic"sv, "sf_heroic"sv, "sf_detective"sv, "sf_cyberpunk"sv, "sf_space"sv, //TODO incomplete
    };

    enum class parse_iso_date_error { invalid_format, invalid_date };

    std::expected<std::chrono::sys_days, parse_iso_date_error> parse_iso_date_fast(std::string_view s) noexcept;
}

using book_id = uint32_t;

struct book_author
{
    explicit book_author(const std::string_view& sep_lfm_name, const char sep)
    {
        std::array<std::reference_wrapper<std::string>, 3> names{last_name, first_name, middle_name};

        for (auto [n, p] : std::views::zip(names, sep_lfm_name | std::views::split(sep)))
        {
            n.get() = std::string_view{p};
        }
    }

    std::string last_name;
    std::string first_name;
    std::string middle_name;

    std::string full_name()
    {
        return std::format("{} {} {}", last_name, first_name, middle_name);
    }
};

struct book_series
{
    std::string name;
    uint32_t    num_in_series;
};

struct book_file
{
    std::string name;
    std::string ext;
    uint32_t    size;
};

struct book_date
{
    explicit book_date() = default;

    explicit book_date(std::string_view s)
    {
        set(s);
    }

    void set(std::string_view s)
    {
        m_date = detail::parse_iso_date_fast(s).value_or(std::chrono::sys_days::min());
    }

    [[nodiscard]] std::chrono::year_month_day get() const
    {
        return std::chrono::year_month_day{m_date};
    }

private:
    std::chrono::sys_days m_date;
};

struct book_item
{
    explicit book_item() = default;

    book_id                  unique_id;
    std::vector<book_author> authors;
    std::vector<std::string> genres;
    std::string              title;
    book_series              series;
    book_file                file;
    bool                     is_deleted;
    book_date                date;
    std::string              lang;
    std::vector<std::string> keywords;
};

using book_map = ankerl::unordered_dense::map<book_id, book_item>;

struct book_collection
{
    book_map items;
};
