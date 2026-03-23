#pragma once

#include "pch.hpp"
#include "ui/LitRealmFrame.hpp"

namespace litrealm
{
    class u8trigram
    {
        // UTF8 codepoints
        union
        {
            uint64_t m_u64;

            struct
            {
                uint64_t m_codepoint0 : 21; // bits [20..0]
                uint64_t m_codepoint1 : 21; // bits [41..21]
                uint64_t m_codepoint2 : 21; // bits [62..42]
                uint64_t m_unused     : 1;  // bits [63..63]
            };
        };

    public:
        explicit u8trigram(const std::array<char32_t, 3>& data) :
                                                                m_codepoint0{data[0]}
                                                              , m_codepoint1{data[1]}
                                                              , m_codepoint2{data[2]}
                                                              , m_unused{} {}

        [[nodiscard]] uint64_t u64() const
        {
            return m_u64;
        }

        [[nodiscard]] char32_t cp0() const
        {
            return m_codepoint0;
        }

        [[nodiscard]] char32_t cp1() const
        {
            return m_codepoint1;
        }

        [[nodiscard]] char32_t cp2() const
        {
            return m_codepoint2;
        }

        bool operator==(const u8trigram& rhs) const
        {
            return m_u64 == rhs.m_u64;
        }
    };

    static_assert(sizeof(u8trigram) == sizeof(uint64_t));
}

template <>
struct ankerl::unordered_dense::hash<litrealm::u8trigram>
{
    using is_avalanching = void;

    uint64_t operator()(const litrealm::u8trigram& tg) const noexcept
    {
        return ankerl::unordered_dense::detail::wyhash::hash(tg.u64());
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

        std::string full_name() const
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
        int32_t                  rate; // [0..5], (-1) - invalid
        std::vector<std::string> keywords;

        bool get_rindex_text(std::string& out) const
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

    using book_map = ankerl::unordered_dense::map<book_item::book_id, book_item>;

    class book_index
    {
        static constexpr size_t   init_buffer_size = 16 * 1024; // measured on real data
        static constexpr char32_t space            = ' ';
        static constexpr auto     utf8proc_opt     = static_cast<utf8proc_option_t>(UTF8PROC_STABLE | UTF8PROC_COMPOSE | UTF8PROC_COMPAT |
            UTF8PROC_CASEFOLD | UTF8PROC_IGNORE);

        std::reference_wrapper<book_map>                          m_book_map;
        ankerl::unordered_dense::map<u8trigram, roaring::Roaring> m_trigram_rindex{};
        std::string                                               m_buffer{};
        book_item::book_id                                        m_book_id{};
        std::array<char32_t, 3>                                   m_cpw{space, space, space};

        void codepoint_window_reset()
        {
            m_cpw[0] = space;
            m_cpw[1] = space;
            m_cpw[2] = space;
        }

        void codepoint_window_push_back(char32_t cp)
        {
            m_cpw[0] = m_cpw[1];
            m_cpw[1] = m_cpw[2];
            m_cpw[2] = cp;
        }

        bool codepoint_window_is_valid() const
        {
            return m_cpw[0] != space && m_cpw[1] != space && m_cpw[2] != space;
        }

    public:
        explicit book_index(book_map& map) :
                                           m_book_map{map}
        {
            m_buffer.reserve(init_buffer_size);
        }

        void set_book_map(book_map& map)
        {
            m_book_map = map;
        }

        bool add(const book_item& book)
        {
            if (!book.get_rindex_text(m_buffer)) [[unlikely]]
            {
                return false;
            }

            m_book_id = book.unique_id;

            codepoint_window_reset();

            auto       u8data      = reinterpret_cast<const utf8proc_uint8_t*>(m_buffer.data());
            const auto u8data_size = static_cast<utf8proc_ssize_t>(m_buffer.size());
            auto       cpos        = utf8proc_ssize_t{};

            while (cpos < u8data_size)
            {
                utf8proc_int32_t ucp{-1};
                cpos += utf8proc_iterate(u8data + cpos, u8data_size - cpos, &ucp);

                if (ucp < 0) [[unlikely]]
                {
                    break;
                }

                std::array<utf8proc_int32_t, 8> dst;
                int                             boundclass{UTF8PROC_BOUNDCLASS_START};

                auto decomp_result = utf8proc_decompose_char(ucp, dst.data(), dst.size(), utf8proc_opt, &boundclass);

                for (utf8proc_ssize_t i = 0; i < decomp_result; i++)
                {
                    auto cp = static_cast<char32_t>(dst[i]);

                    codepoint_window_push_back(cp);

                    if (!codepoint_window_is_valid()) [[unlikely]]
                    {
                        continue;
                    }

                    m_trigram_rindex[u8trigram{m_cpw}].add(m_book_id);
                }
            }

            return true;
        }

        std::vector<std::reference_wrapper<book_item>> search(const std::string_view u8text)
        {
            roaring::Roaring acc{};

            if (u8text.size() < 3)
            {
                return std::vector<std::reference_wrapper<book_item>>{};
            }

            codepoint_window_reset();

            auto       u8data      = reinterpret_cast<const utf8proc_uint8_t*>(u8text.data());
            const auto u8data_size = static_cast<utf8proc_ssize_t>(u8text.size());
            auto       cpos        = utf8proc_ssize_t{};

            while (cpos < u8data_size)
            {
                utf8proc_int32_t ucp{-1};
                cpos += utf8proc_iterate(u8data + cpos, u8data_size - cpos, &ucp);

                if (ucp < 0) [[unlikely]]
                {
                    break;
                }

                std::array<utf8proc_int32_t, 8> dst;
                int                             boundclass{UTF8PROC_BOUNDCLASS_START};

                auto decomp_result = utf8proc_decompose_char(ucp, dst.data(), dst.size(), utf8proc_opt, &boundclass);

                for (utf8proc_ssize_t i = 0; i < decomp_result; i++)
                {
                    auto cp = static_cast<char32_t>(dst[i]);

                    codepoint_window_push_back(cp);

                    if (!codepoint_window_is_valid()) [[likely]]
                    {
                        continue;
                    }

                    if (acc.isEmpty())
                    {
                        acc |= m_trigram_rindex[u8trigram{m_cpw}];
                    }
                    else
                    {
                        acc &= m_trigram_rindex[u8trigram{m_cpw}];
                    }

                    codepoint_window_reset();
                }
            }

            std::vector<std::reference_wrapper<book_item>> result{};

            for (auto book_id : acc)
            {
                if (auto it = m_book_map.get().find(book_id); it != m_book_map.get().end()) [[unlikely]]
                {
                    result.push_back(it->second);
                }
            }

            return result;
        }

        ankerl::unordered_dense::map<u8trigram, roaring::Roaring>& tmap()
        {
            return m_trigram_rindex;
        }
    };

    struct book_collection
    {
        book_map                 data;
        book_index               index;
        std::vector<std::string> failed_items;

        explicit book_collection() :
                                   index{data} {}

        explicit book_collection(book_collection&& other) noexcept :
                                                                   data{std::move(other.data)}
                                                                 , index{std::move(other.index)}
                                                                 , failed_items{std::move(other.failed_items)}
        {
            index.set_book_map(data);
        }

        book_collection& operator=(book_collection&& rhs) noexcept
        {
            data         = std::move(rhs.data);
            index        = std::move(rhs.index);
            failed_items = std::move(rhs.failed_items);
            index.set_book_map(data);
            return *this;
        }

        book_collection(const book_collection&)            = delete;
        book_collection& operator=(const book_collection&) = delete;

        std::expected<void, std::string> emplace(book_item& book)
        {
            const auto unique_id = book.unique_id;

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

template <>
struct std::formatter<litrealm::book_author> : std::formatter<std::string>
{
    template <typename FormatContext>
    auto format(const litrealm::book_author& author, FormatContext& ctx) const
    {
        return std::formatter<std::string>::format(author.full_name(), ctx);
    }
};

template <std::ranges::input_range R> requires std::same_as<std::ranges::range_value_t<R>, litrealm::book_author>
struct std::formatter<R> : std::formatter<std::string>
{
    auto format(const R& authors, std::format_context& ctx) const
    {
        std::string result;

        for (const auto& author : authors)
        {
            if (!result.empty())
            {
                result += ", ";
            }

            result += author.full_name();
        }

        return std::formatter<std::string>::format(result, ctx);
    }
};

template <>
struct std::formatter<litrealm::book_item> : std::formatter<std::string>
{
    template <typename FormatContext>
    auto format(const litrealm::book_item& item, FormatContext& ctx) const
    {
        std::string s{};

        s += std::format("{}", item.authors);
        s += ": ";
        s += item.title;

        return std::formatter<std::string>::format(s, ctx);
    }
};

template <>
struct std::formatter<std::reference_wrapper<litrealm::book_item>> : std::formatter<litrealm::book_item>
{
    template <typename FormatContext>
    auto format(const std::reference_wrapper<litrealm::book_item>& ref, FormatContext& ctx) const
    {
        return std::formatter<litrealm::book_item>::format(ref.get(), ctx);
    }
};
