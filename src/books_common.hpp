#pragma once

#include "pch.hpp"
#include "ui/LitRealmFrame.hpp"

namespace litrealm
{
    struct u8trigram
    {
        // UTF8 codepoints
        union
        {
            uint64_t u64;

            struct
            {
                uint64_t codepoint0 : 21; // bits [20..0]
                uint64_t codepoint1 : 21; // bits [41..21]
                uint64_t codepoint2 : 21; // bits [62..42]
                uint64_t unused     : 1;  // bits [63..63]
            };
        };

        explicit u8trigram(char32_t cp0, char32_t cp1, char32_t cp2) :
                                                                     codepoint0{cp0}
                                                                   , codepoint1{cp1}
                                                                   , codepoint2{cp2}
                                                                   , unused{} {}
    };

    static_assert(sizeof(u8trigram) == sizeof(uint64_t));
}

template <>
struct ankerl::unordered_dense::hash<litrealm::u8trigram>
{
    using is_avalanching = void;

    uint64_t operator()(const litrealm::u8trigram& tg) const noexcept
    {
        return ankerl::unordered_dense::detail::wyhash::hash(tg.u64);
    }
};

namespace litrealm
{
    namespace detail
    {
        enum class parse_iso_date_error { invalid_format, invalid_date };

        std::expected<std::chrono::sys_days, parse_iso_date_error> parse_iso_date_fast(std::string_view s) noexcept;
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
            std::from_chars(bs_num_in_series.data(), bs_num_in_series.data() + bs_num_in_series.size(), num_in_series);
        }

        std::string name;
        uint32_t    num_in_series{};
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

    struct book_item final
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
        int32_t                  rate; // [0..5], (-1) - invalid
        std::vector<std::string> keywords;

        bool get_search_text(std::string& out) const
        {
            out.clear();

            for (auto author : authors)
            {
                out.append(author.full_name());
                out.append(" ");
            }

            for (auto genre : genres)
            {
                out.append(genre);
                out.append(" ");
            }

            out.append(title);
            out.append(" ");

            out.append(series.name);
            out.append(" ");

            for (auto keyword : keywords)
            {
                out.append(keyword);
                out.append(" ");
            }

            return !out.empty();
        }
    };

    struct book_index
    {
        ankerl::unordered_dense::map<u8trigram, roaring::Roaring> m_trigram_rindex;
        std::string                                               m_buffer;
        static constexpr size_t                                   init_buffer_size = 2048;

        explicit book_index()
        {
            m_buffer.reserve(init_buffer_size);
        }

        bool add(const book_item& book)
        {
            if (!book.get_search_text(m_buffer)) [[unlikely]]
            {
                return false;
            }

            //todo utf8proc lib normalization and get trigrams, roaring::Roaring is set of book_id's

            return true;
        }
    };

    struct book_collection
    {
        using book_map = ankerl::unordered_dense::map<book_item::book_id, book_item>;

        book_map   data;
        book_index index;

        std::expected<void, std::string> emplace(book_item& book)
        {
            auto unique_id = book.unique_id;

            if (!index.add(book))
            {
                return std::unexpected{std::format("Can't create search index for book id: \"{}\"", unique_id)};
            }

            if (auto [_, ok] = data.try_emplace(unique_id, std::move(book)); !ok)
            {
                return std::unexpected{std::format("Non unique book id: \"{}\"", unique_id)};
            }

            return {};
        }
    };
}
