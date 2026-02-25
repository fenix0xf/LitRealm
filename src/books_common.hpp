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
    explicit book_date(std::string_view s) : _date{detail::parse_iso_date_fast(s).value_or(std::chrono::sys_days::min())} {}

    void set(std::string_view s)
    {
        _date = detail::parse_iso_date_fast(s).value_or(std::chrono::sys_days::min());
    }

    [[nodiscard]] std::chrono::year_month_day get() const
    {
        return std::chrono::year_month_day{_date};
    }

private:
    std::chrono::sys_days _date;
};

// DEFAULTSTRUCTURE = 'AUTHOR;GENRE;TITLE;SERIES;SERNO;FILE;SIZE;LIBID;DEL;EXT;DATE;LANG;LIBRATE;KEYWORDS';
struct book_item
{
    explicit book_item() = default;

    book_id                  unique_id{};
    std::vector<book_author> authors;
    std::vector<std::string> genres;
    std::string              title;
    book_series              series;
    book_file                file;
    bool                     is_deleted{};
    book_date                date;
    std::string              lang;
    std::vector<std::string> keywords;
};

struct book_collection
{
    ankerl::unordered_dense::map<book_id, book_item> items;
};
