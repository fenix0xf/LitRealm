#pragma once

#include "pch.hpp"

namespace litrealm
{
    // Converts translated text back to the UTF-8 std::string used by the error results.
    inline std::string to_utf8(const wxString& text)
    {
        return text.utf8_string();
    }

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
        static constexpr size_t size = 3;

        explicit u8trigram(const std::array<char32_t, size>& data) :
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

        [[nodiscard]] bool is_valid() const
        {
            return m_date != std::chrono::sys_days::min();
        }

    private:
        std::chrono::sys_days m_date{std::chrono::sys_days::min()};
    };

    struct book_item
    {
        using book_id = uint32_t;

        explicit book_item() = default;

        book_id                  unique_id{};
        uint32_t                 source{}; // index in book_collection::source_archives
        std::vector<book_author> authors;
        std::vector<std::string> genres;
        std::string              title;
        book_series              series;
        book_file                file;
        bool                     is_deleted{};
        book_date                date;
        std::string              lang;
        int32_t                  rate{-1}; // [0..5], (-1) - invalid
        std::vector<std::string> keywords;

        bool rindex_text(std::string& out) const
        {
            out.clear();

            for (const auto& author : authors)
            {
                out.append(author.full_name());
                out.append(" ");
            }

            for (const auto& genre : genres)
            {
                out.append(genre);
                out.append(" ");
            }

            out.append(title);
            out.append(" ");

            out.append(series.name);
            out.append(" ");

            for (const auto& keyword : keywords)
            {
                out.append(keyword);
                out.append(" ");
            }

            return !out.empty();
        }

        [[nodiscard]] size_t weight() const
        {
            size_t weight{};

            for (const auto& author : authors)
            {
                weight += author.last_name.size() + author.first_name.size() + author.middle_name.size();
            }

            for (const auto& genre : genres)
            {
                weight += genre.size();
            }

            weight += title.size();
            weight += series.name.size();
            weight += file.name.size() + file.ext.size() + file.size ? 1 : 0;
            weight += lang.size();
            weight += rate >= 0 ? 1 : 0;

            for (const auto& keyword : keywords)
            {
                weight += keyword.size();
            }

            return weight;
        }
    };

    using book_map = ankerl::unordered_dense::map<book_item::book_id, book_item>;

    class book_index
    {
        static constexpr size_t   init_buffer_size   = 16 * 1024; // measured on real data
        // The longest decomposition of a single codepoint in the shipped data is 18 codepoints
        // (U+FDFA, measured over all codepoints with the options below), so this buffer never
        // truncates and utf8proc never has to report a larger required size.
        static constexpr size_t   decomp_buffer_size = 32;
        static constexpr char32_t space              = ' ';
        // Diacritic-insensitive search normalization: "ё" -> "е", "й" -> "и",
        // "Brontë" -> "bronte". Marks are stripped instead of recomposed.
        static constexpr auto utf8proc_opt = static_cast<utf8proc_option_t>(
            UTF8PROC_STABLE | UTF8PROC_DECOMPOSE | UTF8PROC_COMPAT | UTF8PROC_CASEFOLD | UTF8PROC_STRIPMARK | UTF8PROC_IGNORE);

        ankerl::unordered_dense::map<u8trigram, roaring::Roaring> m_trigram_rindex{};
        std::string                                               m_buffer{};

        static void cpw_push_back(std::array<char32_t, 3>& cpw, char32_t u8codepoint)
        {
            cpw[0] = cpw[1];
            cpw[1] = cpw[2];
            cpw[2] = u8codepoint;
        }

        [[nodiscard]] static bool cpw_is_valid(const std::array<char32_t, 3>& cpw)
        {
            return cpw[0] != space && cpw[1] != space && cpw[2] != space;
        }

        // utf8proc_decompose_char() writes a truncated decomposition and returns the required size when
        // the value does not fit, so decomp_buffer_size has to cover the shipped data; a value that does
        // not fit is sized again without a buffer and written once more.
        [[nodiscard]] static utf8proc_ssize_t decompose(const utf8proc_int32_t ucp, std::vector<utf8proc_int32_t>& dst)
        {
            int boundclass{UTF8PROC_BOUNDCLASS_START};

            const auto result = utf8proc_decompose_char(ucp, dst.data(), static_cast<utf8proc_ssize_t>(dst.size()), utf8proc_opt, &boundclass);

            if (result <= static_cast<utf8proc_ssize_t>(dst.size())) [[likely]]
            {
                return result < 0 ? 0 : result;
            }

            // The value did not fit, and utf8proc formed pointers past the end of the buffer while
            // reporting the size, so ask for the size again without a buffer before writing.
            boundclass = UTF8PROC_BOUNDCLASS_START;

            const auto required = utf8proc_decompose_char(ucp, nullptr, 0, utf8proc_opt, &boundclass);

            if (required <= 0) [[unlikely]]
            {
                return 0;
            }

            dst.resize(static_cast<size_t>(required));
            boundclass = UTF8PROC_BOUNDCLASS_START;

            return utf8proc_decompose_char(ucp, dst.data(), required, utf8proc_opt, &boundclass);
        }

    public:
        explicit book_index()
        {
            m_buffer.reserve(init_buffer_size);
        }

        // Applies the same Unicode normalization used for indexing and searching.
        [[nodiscard]] static std::string normalize(const std::string_view u8text)
        {
            std::string out;
            out.reserve(u8text.size());

            auto       u8data      = reinterpret_cast<const utf8proc_uint8_t*>(u8text.data());
            const auto u8data_size = static_cast<utf8proc_ssize_t>(u8text.size());
            auto       cpos        = utf8proc_ssize_t{};

            std::vector<utf8proc_int32_t> dst(decomp_buffer_size);

            while (cpos < u8data_size)
            {
                utf8proc_int32_t ucp{-1};
                cpos += utf8proc_iterate(u8data + cpos, u8data_size - cpos, &ucp);

                if (ucp < 0) [[unlikely]]
                {
                    break;
                }

                const auto decomp_size = decompose(ucp, dst);

                for (utf8proc_ssize_t i = 0; i < decomp_size; i++)
                {
                    std::array<utf8proc_uint8_t, 4> encoded;
                    const auto                      encoded_size = utf8proc_encode_char(dst[i], encoded.data());

                    out.append(reinterpret_cast<const char*>(encoded.data()), static_cast<size_t>(encoded_size));
                }
            }

            return out;
        }

        [[nodiscard]] static size_t codepoint_count(const std::string_view u8text) noexcept
        {
            size_t count{};

            auto       u8data      = reinterpret_cast<const utf8proc_uint8_t*>(u8text.data());
            const auto u8data_size = static_cast<utf8proc_ssize_t>(u8text.size());

            for (utf8proc_ssize_t cpos = 0; cpos < u8data_size;)
            {
                utf8proc_int32_t ucp{-1};
                const auto       step = utf8proc_iterate(u8data + cpos, u8data_size - cpos, &ucp);

                if (step <= 0) [[unlikely]]
                {
                    break;
                }

                cpos += step;
                ++count;
            }

            return count;
        }

        // Splits normalized text into runs of Unicode letters and digits.
        // Punctuation, whitespace and combining marks are separators.
        [[nodiscard]] static std::vector<std::string_view> search_tokens(const std::string_view normalized_text)
        {
            std::vector<std::string_view> tokens;
            size_t                        token_start = std::string_view::npos;

            for (size_t pos = 0; pos < normalized_text.size();)
            {
                utf8proc_int32_t codepoint{-1};
                const auto       step = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(normalized_text.data() + pos),
                                                   static_cast<utf8proc_ssize_t>(normalized_text.size() - pos),
                                                   &codepoint);

                if (step <= 0) [[unlikely]]
                {
                    break;
                }

                const auto category = utf8proc_category(codepoint);
                const bool is_word  = category == UTF8PROC_CATEGORY_LU || category == UTF8PROC_CATEGORY_LL
                                   || category == UTF8PROC_CATEGORY_LT || category == UTF8PROC_CATEGORY_LM
                                   || category == UTF8PROC_CATEGORY_LO || category == UTF8PROC_CATEGORY_ND
                                   || category == UTF8PROC_CATEGORY_NL || category == UTF8PROC_CATEGORY_NO;

                if (is_word)
                {
                    if (token_start == std::string_view::npos)
                    {
                        token_start = pos;
                    }
                }
                else if (token_start != std::string_view::npos)
                {
                    tokens.emplace_back(normalized_text.substr(token_start, pos - token_start));
                    token_start = std::string_view::npos;
                }

                pos += static_cast<size_t>(step);
            }

            if (token_start != std::string_view::npos)
            {
                tokens.emplace_back(normalized_text.substr(token_start));
            }

            return tokens;
        }

        bool add(const book_item& book)
        {
            if (!book.rindex_text(m_buffer)) [[unlikely]]
            {
                return false;
            }

            std::array<char32_t, 3> cpw{space, space, space};

            auto       u8data      = reinterpret_cast<const utf8proc_uint8_t*>(m_buffer.data());
            const auto u8data_size = static_cast<utf8proc_ssize_t>(m_buffer.size());
            auto       cpos        = utf8proc_ssize_t{};

            std::vector<utf8proc_int32_t> dst(decomp_buffer_size);

            while (cpos < u8data_size)
            {
                utf8proc_int32_t ucp{-1};
                cpos += utf8proc_iterate(u8data + cpos, u8data_size - cpos, &ucp);

                if (ucp < 0) [[unlikely]]
                {
                    break;
                }

                const auto decomp_size = decompose(ucp, dst);

                for (utf8proc_ssize_t i = 0; i < decomp_size; i++)
                {
                    cpw_push_back(cpw, static_cast<char32_t>(dst[i]));

                    if (!cpw_is_valid(cpw)) [[unlikely]]
                    {
                        continue;
                    }

                    m_trigram_rindex[u8trigram{cpw}].add(book.unique_id);
                }
            }

            return true;
        }

        using book_ids = std::vector<book_item::book_id>;

        book_ids search(const std::string_view u8text) const
        {
            const std::string normalized = normalize(u8text);

            if (normalized.size() < u8trigram::size)
            {
                return book_ids{};
            }

            roaring::Roaring acc{};
            bool            first{true};

            std::array<char32_t, 3> cpw{space, space, space};

            auto       u8data      = reinterpret_cast<const utf8proc_uint8_t*>(normalized.data());
            const auto u8data_size = static_cast<utf8proc_ssize_t>(normalized.size());
            auto       cpos        = utf8proc_ssize_t{};

            while (cpos < u8data_size)
            {
                utf8proc_int32_t ucp{-1};
                cpos += utf8proc_iterate(u8data + cpos, u8data_size - cpos, &ucp);

                if (ucp < 0) [[unlikely]]
                {
                    break;
                }

                cpw_push_back(cpw, static_cast<char32_t>(ucp));

                if (!cpw_is_valid(cpw)) [[unlikely]]
                {
                    continue;
                }

                const auto it = m_trigram_rindex.find(u8trigram{cpw});

                if (it == m_trigram_rindex.end())
                {
                    // A required trigram is absent, so the intersection is empty.
                    return book_ids{};
                }

                if (first)
                {
                    acc   = it->second;
                    first = false;
                }
                else
                {
                    acc &= it->second;
                }
            }

            static_assert(std::is_same_v<book_ids::value_type, uint32_t>);

            book_ids result{};
            result.resize(acc.cardinality());
            acc.toUint32Array(result.data());

            return result;
        }

        void append(const book_index& index)
        {
            for (const auto& [trigram, roaring] : index.m_trigram_rindex)
            {
                m_trigram_rindex[trigram] |= roaring;
            }
        }

        void remove_ids(const std::span<const book_item::book_id> ids)
        {
            roaring::Roaring excluded;

            for (auto id : ids)
            {
                excluded.add(id);
            }

            for (auto& [trigram, roaring] : m_trigram_rindex)
            {
                roaring -= excluded;
            }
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

template <>
struct std::formatter<std::reference_wrapper<const litrealm::book_item>> : std::formatter<litrealm::book_item>
{
    template <typename FormatContext>
    auto format(const std::reference_wrapper<const litrealm::book_item>& ref, FormatContext& ctx) const
    {
        return std::formatter<litrealm::book_item>::format(ref.get(), ctx);
    }
};

namespace litrealm
{
    enum class books_filter
    {
        active,
        all,
        deleted,
    };

    struct search_options
    {
        books_filter             filter{books_filter::active};
        const std::atomic<bool>* cancel{};
    };

    struct book_collection
    {
        using books = std::vector<std::reference_wrapper<const book_item>>;

        std::filesystem::path              inpx_path;
        std::vector<std::filesystem::path> source_archives; // .zip paths relative to inpx_path.parent_path()
        std::string                        collection_name;
        std::string                        version;

        book_map                 data;
        book_index               index;
        std::vector<std::string> failed_items;

        book_collection()                             = default;
        book_collection(book_collection&&)            = default;
        book_collection& operator=(book_collection&&) = default;

        book_collection(const book_collection&)            = delete;
        book_collection& operator=(const book_collection&) = delete;

        std::expected<void, std::string> emplace(book_item&& book)
        {
            const auto unique_id = book.unique_id;

            // move the book into the map first, so the search index only ever references stored books
            auto [it, inserted] = data.try_emplace(unique_id, std::move(book));

            if (!inserted) [[unlikely]]
            {
                return std::unexpected{std::format("Non unique book id: \"{}\"; {}", unique_id, it->second)};
            }

            // use book by const reference
            if (!index.add(it->second)) [[unlikely]]
            {
                data.erase(it);
                return std::unexpected{std::format("Can't create search index for book id: \"{}\"", unique_id)};
            }

            return {};
        }

        books search(const std::string_view u8text, const search_options options = {}) const
        {
            if (options.cancel && options.cancel->load())
            {
                return books{};
            }

            const std::string normalized_query = book_index::normalize(u8text);
            const auto        all_tokens       = book_index::search_tokens(normalized_query);

            std::vector<std::string_view> tokens;
            tokens.reserve(all_tokens.size());

            for (auto token : all_tokens)
            {
                // Ignore punctuation-only fragments and short words (initials).
                if (book_index::codepoint_count(token) >= u8trigram::size)
                {
                    tokens.push_back(token);
                }
            }

            if (tokens.empty())
            {
                return books{};
            }

            book_index::book_ids ids = index.search(tokens.front());

            for (size_t i = 1; i < tokens.size() && !ids.empty(); ++i)
            {
                const auto           next = index.search(tokens[i]);
                book_index::book_ids intersection;
                intersection.resize(std::min(ids.size(), next.size()));

                const auto end = std::set_intersection(ids.begin(), ids.end(), next.begin(), next.end(), intersection.begin());
                intersection.resize(static_cast<size_t>(end - intersection.begin()));
                ids.swap(intersection);
            }

            books       result{};
            std::string buffer{};
            size_t      checked{};

            for (auto book_id : ids)
            {
                if (((++checked & 0xFFu) == 0) && options.cancel && options.cancel->load())
                {
                    return books{};
                }

                const auto it = data.find(book_id);

                if (it == data.end()) [[unlikely]]
                {
                    continue;
                }

                const auto& book = it->second;

                if (options.filter == books_filter::active && book.is_deleted)
                {
                    continue;
                }

                if (options.filter == books_filter::deleted && !book.is_deleted)
                {
                    continue;
                }

                // The trigram index is only a prefilter; confirm every token on normalized text.
                book.rindex_text(buffer);
                const std::string normalized_text = book_index::normalize(buffer);
                bool              matches         = true;

                for (auto token : tokens)
                {
                    if (normalized_text.find(token) == std::string::npos)
                    {
                        matches = false;
                        break;
                    }
                }

                if (matches)
                {
                    result.emplace_back(book);
                }
            }

            return result;
        }
    };
}
