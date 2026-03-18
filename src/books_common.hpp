#pragma once

#include "pch.hpp"

namespace litrealm
{
    namespace detail
    {
        enum class parse_iso_date_error { invalid_format, invalid_date };

        std::expected<std::chrono::sys_days, parse_iso_date_error> parse_iso_date_fast(std::string_view s) noexcept;

        std::expected<std::string, std::string> normalize_utf8_fast(std::string_view s) noexcept;
    }

    struct book_author
    {
        book_author() = delete;

        explicit book_author(std::string_view sep_lfm_name, const char sep)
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
        book_series() = default;

        explicit book_series(std::string_view bs_name, std::string_view bs_num_in_series) :
                                                                                          name{bs_name}
        {
            // no error checking
            std::from_chars(bs_num_in_series.data(), bs_num_in_series.data() + bs_num_in_series.size(), num);
        }

        std::string name;
        uint32_t    num{};
    };

    struct book_file
    {
        book_file() = default;

        explicit book_file(std::string_view bf_name, std::string_view bf_ext, std::string_view bf_size) :
            name{bf_name}
          , ext{bf_ext}
        {
            // no error checking
            std::from_chars(bf_size.data(), bf_size.data() + bf_size.size(), size);
        }

        std::string name;
        std::string ext;
        uint32_t    size{};
    };

    struct book_date
    {
        explicit book_date() = default;

        explicit book_date(std::string_view s)
        {
            m_date = detail::parse_iso_date_fast(s).value_or(std::chrono::sys_days::min());
        }

        [[nodiscard]] std::chrono::year_month_day get() const
        {
            return std::chrono::year_month_day{m_date};
        }

    private:
        std::chrono::sys_days m_date{std::chrono::sys_days::min()};
    };

    struct book_item
    {
        using book_id = uint32_t;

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
        std::string              rate; //todo: change type to uint32_t?
        std::vector<std::string> keywords;
    };


    struct book_collection
    {
        // 3 UTF8 codepoints
        // bits [62..42] = codepoint_0  (21 bit)
        // bits [41..21] = codepoint_1  (21 bit)
        // bits [20.. 0] = codepoint_2  (21 bit)
        // todo: should be moved to a separate class/bitfield
        using trigram = uint64_t;

        using book_map   = ankerl::unordered_dense::map<book_item::book_id, book_item>;
        using book_index = ankerl::unordered_dense::map<trigram, roaring::Roaring>;

        book_map   data;
        book_index index;
    };
}
