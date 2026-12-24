#pragma once

#include "pch.hpp"

namespace litrealm
{
    // Converts translated text back to the UTF-8 std::string used by the error results.
    inline std::string to_utf8(const wxString& text)
    {
        return text.utf8_string();
    }

    inline std::string path_to_utf8(const std::filesystem::path& path)
    {
        const auto u8 = path.u8string();
        return std::string{reinterpret_cast<const char*>(u8.data()), u8.size()};
    }

    inline std::filesystem::path path_from_utf8(const std::string_view text)
    {
        return std::filesystem::path{std::u8string_view{reinterpret_cast<const char8_t*>(text.data()), text.size()}};
    }

    inline wxString error_message_to_wx(const std::string& message)
    {
#ifdef _WIN32
        return wxString{message};
#else
        return wxString::FromUTF8(message.data(), message.size());
#endif
    }

    class u8trigram
    {
        // Three 21-bit codepoints in one 64-bit word: [20..0], [41..21], [62..42].
        static constexpr uint64_t codepoint_mask = (uint64_t{1} << 21) - 1;

        uint64_t m_u64{};

    public:
        static constexpr size_t size = 3;

        explicit u8trigram(const std::array<char32_t, size>& data) :
            m_u64{(uint64_t{data[0]} & codepoint_mask) | ((uint64_t{data[1]} & codepoint_mask) << 21)
                  | ((uint64_t{data[2]} & codepoint_mask) << 42)}
        {}

        [[nodiscard]] static constexpr u8trigram from_u64(const uint64_t raw) noexcept
        {
            u8trigram tg;
            tg.m_u64 = raw;
            return tg;
        }

    private:
        constexpr u8trigram() noexcept = default;

    public:

        [[nodiscard]] uint64_t u64() const
        {
            return m_u64;
        }

        [[nodiscard]] char32_t cp0() const
        {
            return static_cast<char32_t>(m_u64 & codepoint_mask);
        }

        [[nodiscard]] char32_t cp1() const
        {
            return static_cast<char32_t>((m_u64 >> 21) & codepoint_mask);
        }

        [[nodiscard]] char32_t cp2() const
        {
            return static_cast<char32_t>((m_u64 >> 42) & codepoint_mask);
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

        // Parses the whole view as a decimal unsigned number; a partial match such as "123abc" is not a match.
        // The value is written only on a full match, so a caller that ignores the result keeps its zero.
        inline bool parse_u32(const std::string_view text, uint32_t& value) noexcept
        {
            uint32_t   parsed{};
            const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);

            if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
            {
                return false;
            }

            value = parsed;
            return true;
        }
    }

    struct book_author
    {
        book_author() = delete;

        book_author(std::string last, std::string first, std::string middle) :
            last_name{std::move(last)}
          , first_name{std::move(first)}
          , middle_name{std::move(middle)}
        {}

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
            std::string result;
            result.reserve(last_name.size() + first_name.size() + middle_name.size() + 2);

            for (const std::string_view part : {std::string_view{last_name}, std::string_view{first_name}, std::string_view{middle_name}})
            {
                if (part.empty())
                {
                    continue;
                }

                if (!result.empty())
                {
                    result.push_back(' ');
                }

                result.append(part);
            }

            return result;
        }
    };

    struct book_series
    {
        book_series() = default;

        explicit book_series(std::string_view bs_name, std::string_view bs_num_in_series) : name{bs_name}
        {
            // A value that is not a whole number leaves the number at zero.
            detail::parse_u32(bs_num_in_series, num_in_series);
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
            // A value that is not a whole number leaves the size at zero.
            detail::parse_u32(bf_size, size);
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

        [[nodiscard]] static constexpr book_date from_sys_days(const std::chrono::sys_days d) noexcept
        {
            book_date bd;
            bd.m_date = d;
            return bd;
        }

        [[nodiscard]] std::chrono::year_month_day get() const
        {
            return std::chrono::year_month_day{m_date};
        }

        [[nodiscard]] std::chrono::sys_days sys_days() const noexcept
        {
            return m_date;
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

        void rindex_text(std::string& out) const
        {
            out.clear();

            for (const auto& author : authors)
            {
                if (!author.last_name.empty())
                {
                    out.append(author.last_name);
                    out.push_back(' ');
                }

                if (!author.first_name.empty())
                {
                    out.append(author.first_name);
                    out.push_back(' ');
                }

                if (!author.middle_name.empty())
                {
                    out.append(author.middle_name);
                    out.push_back(' ');
                }
            }

            for (const auto& genre : genres)
            {
                out.append(genre);
                out.push_back(' ');
            }

            out.append(title);
            out.push_back(' ');

            out.append(series.name);
            out.push_back(' ');

            for (const auto& keyword : keywords)
            {
                out.append(keyword);
                out.push_back(' ');
            }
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
        [[nodiscard]] static std::span<const utf8proc_int32_t> decompose(const utf8proc_int32_t                        ucp,
                                                                         std::array<utf8proc_int32_t, decomp_buffer_size>& stack_dst,
                                                                         std::vector<utf8proc_int32_t>&                    heap_dst)
        {
            int boundclass{UTF8PROC_BOUNDCLASS_START};

            const auto result = utf8proc_decompose_char(ucp,
                                                        stack_dst.data(),
                                                        static_cast<utf8proc_ssize_t>(stack_dst.size()),
                                                        utf8proc_opt,
                                                        &boundclass);

            if (result <= static_cast<utf8proc_ssize_t>(stack_dst.size())) [[likely]]
            {
                return result <= 0 ? std::span<const utf8proc_int32_t>{}
                                   : std::span<const utf8proc_int32_t>{stack_dst.data(), static_cast<size_t>(result)};
            }

            // The value did not fit, and utf8proc formed pointers past the end of the buffer while
            // reporting the size, so ask for the size again without a buffer before writing.
            boundclass = UTF8PROC_BOUNDCLASS_START;

            const auto required = utf8proc_decompose_char(ucp, nullptr, 0, utf8proc_opt, &boundclass);

            if (required <= 0) [[unlikely]]
            {
                return {};
            }

            heap_dst.resize(static_cast<size_t>(required));
            boundclass = UTF8PROC_BOUNDCLASS_START;

            const auto written = utf8proc_decompose_char(ucp, heap_dst.data(), required, utf8proc_opt, &boundclass);
            return written <= 0 ? std::span<const utf8proc_int32_t>{}
                                : std::span<const utf8proc_int32_t>{heap_dst.data(), static_cast<size_t>(written)};
        }

    public:
        explicit book_index()
        {
            m_buffer.reserve(init_buffer_size);
        }

        // Applies the same Unicode normalization used for indexing and searching, reusing `out`.
        static void normalize_into(const std::string_view u8text, std::string& out)
        {
            out.clear();
            if (out.capacity() < u8text.size())
            {
                out.reserve(u8text.size());
            }

            auto       u8data      = reinterpret_cast<const utf8proc_uint8_t*>(u8text.data());
            const auto u8data_size = static_cast<utf8proc_ssize_t>(u8text.size());
            auto       cpos        = utf8proc_ssize_t{};

            std::array<utf8proc_int32_t, decomp_buffer_size> stack_dst;
            std::vector<utf8proc_int32_t>                    heap_dst;

            while (cpos < u8data_size)
            {
                utf8proc_int32_t ucp{-1};
                const auto       step = utf8proc_iterate(u8data + cpos, u8data_size - cpos, &ucp);

                if (step <= 0 || ucp < 0) [[unlikely]]
                {
                    ++cpos;
                    out.push_back(' ');
                    continue;
                }

                cpos += step;

                for (const utf8proc_int32_t cp : decompose(ucp, stack_dst, heap_dst))
                {
                    std::array<utf8proc_uint8_t, 4> encoded;
                    const auto                      encoded_size = utf8proc_encode_char(cp, encoded.data());

                    if (encoded_size > 0)
                    {
                        out.append(reinterpret_cast<const char*>(encoded.data()), static_cast<size_t>(encoded_size));
                    }
                }
            }
        }

        // Applies the same Unicode normalization used for indexing and searching.
        [[nodiscard]] static std::string normalize(const std::string_view u8text)
        {
            std::string out;
            normalize_into(u8text, out);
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
                    ++cpos;
                    continue;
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
                    if (token_start != std::string_view::npos)
                    {
                        tokens.emplace_back(normalized_text.substr(token_start, pos - token_start));
                        token_start = std::string_view::npos;
                    }

                    ++pos;
                    continue;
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

        void add(const book_item& book)
        {
            book.rindex_text(m_buffer);

            std::array<char32_t, 3> cpw{space, space, space};

            auto       u8data      = reinterpret_cast<const utf8proc_uint8_t*>(m_buffer.data());
            const auto u8data_size = static_cast<utf8proc_ssize_t>(m_buffer.size());
            auto       cpos        = utf8proc_ssize_t{};

            std::array<utf8proc_int32_t, decomp_buffer_size> stack_dst;
            std::vector<utf8proc_int32_t>                    heap_dst;

            while (cpos < u8data_size)
            {
                utf8proc_int32_t ucp{-1};
                const auto       step = utf8proc_iterate(u8data + cpos, u8data_size - cpos, &ucp);

                if (step <= 0 || ucp < 0) [[unlikely]]
                {
                    ++cpos;
                    cpw_push_back(cpw, space);
                    continue;
                }

                cpos += step;

                for (const utf8proc_int32_t cp : decompose(ucp, stack_dst, heap_dst))
                {
                    cpw_push_back(cpw, static_cast<char32_t>(cp));

                    if (!cpw_is_valid(cpw)) [[unlikely]]
                    {
                        continue;
                    }

                    m_trigram_rindex[u8trigram{cpw}].add(book.unique_id);
                }
            }
        }

        using book_ids = std::vector<book_item::book_id>;

        roaring::Roaring search_normalized_tokens_bitmap(const std::span<const std::string_view> tokens,
                                                         const std::atomic<bool>*                cancel = nullptr) const
        {
            std::vector<const roaring::Roaring*> postings;

            for (const std::string_view token : tokens)
            {
                if (cancel && cancel->load(std::memory_order_relaxed))
                {
                    return roaring::Roaring{};
                }

                std::array<char32_t, 3> cpw{space, space, space};

                auto       u8data      = reinterpret_cast<const utf8proc_uint8_t*>(token.data());
                const auto u8data_size = static_cast<utf8proc_ssize_t>(token.size());
                auto       cpos        = utf8proc_ssize_t{};

                while (cpos < u8data_size)
                {
                    utf8proc_int32_t ucp{-1};
                    const auto       step = utf8proc_iterate(u8data + cpos, u8data_size - cpos, &ucp);

                    if (step <= 0 || ucp < 0) [[unlikely]]
                    {
                        ++cpos;
                        cpw_push_back(cpw, space);
                        continue;
                    }

                    cpos += step;
                    cpw_push_back(cpw, static_cast<char32_t>(ucp));

                    if (!cpw_is_valid(cpw)) [[unlikely]]
                    {
                        continue;
                    }

                    const auto it = m_trigram_rindex.find(u8trigram{cpw});

                    if (it == m_trigram_rindex.end())
                    {
                        // A required trigram is absent, so the intersection is empty.
                        return roaring::Roaring{};
                    }

                    postings.push_back(&it->second);
                }
            }

            if (postings.empty())
            {
                return roaring::Roaring{};
            }

            std::ranges::sort(postings, [](const roaring::Roaring* lhs, const roaring::Roaring* rhs)
            {
                const auto lhs_card = lhs->cardinality();
                const auto rhs_card = rhs->cardinality();
                return lhs_card != rhs_card ? lhs_card < rhs_card : lhs < rhs;
            });
            postings.erase(std::unique(postings.begin(), postings.end()), postings.end());

            roaring::Roaring acc = *postings.front();

            for (size_t i = 1; i < postings.size() && !acc.isEmpty(); ++i)
            {
                if (cancel && cancel->load(std::memory_order_relaxed))
                {
                    return roaring::Roaring{};
                }

                acc &= *postings[i];
            }

            return acc;
        }

        book_ids search_normalized_tokens(const std::span<const std::string_view> tokens,
                                          const std::atomic<bool>*                cancel = nullptr) const
        {
            const roaring::Roaring acc = search_normalized_tokens_bitmap(tokens, cancel);

            if (acc.isEmpty())
            {
                return book_ids{};
            }

            static_assert(std::is_same_v<book_ids::value_type, uint32_t>);

            book_ids result{};
            result.resize(acc.cardinality());
            acc.toUint32Array(result.data());

            return result;
        }

        book_ids search(const std::string_view u8text) const
        {
            const std::string normalized = normalize(u8text);

            if (normalized.size() < u8trigram::size)
            {
                return book_ids{};
            }

            const std::array<std::string_view, 1> single{normalized};
            return search_normalized_tokens(single);
        }

        void append(book_index&& index)
        {
            for (auto& [trigram, roaring] : index.m_trigram_rindex)
            {
                if (auto [it, inserted] = m_trigram_rindex.try_emplace(trigram, std::move(roaring)); !inserted)
                {
                    it->second |= roaring;
                }
            }

            index.m_trigram_rindex.clear();
        }

        void optimize() noexcept
        {
            for (auto& [trigram, roaring] : m_trigram_rindex)
            {
                roaring.runOptimize();
            }
        }

        [[nodiscard]] const ankerl::unordered_dense::map<u8trigram, roaring::Roaring>& entries() const noexcept
        {
            return m_trigram_rindex;
        }

        void reserve_trigrams(const size_t count)
        {
            m_trigram_rindex.reserve(count);
        }

        void emplace_trigram(const u8trigram tg, roaring::Roaring&& roaring)
        {
            m_trigram_rindex.try_emplace(tg, std::move(roaring));
        }

        void remove_ids(const std::span<const book_item::book_id> ids)
        {
            roaring::Roaring excluded;

            for (auto id : ids)
            {
                excluded.add(id);
            }

            for (auto it = m_trigram_rindex.begin(); it != m_trigram_rindex.end();)
            {
                it->second -= excluded;

                if (it->second.isEmpty())
                {
                    it = m_trigram_rindex.erase(it);
                }
                else
                {
                    ++it;
                }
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

namespace ui
{
    [[nodiscard]] std::string_view genre_group_for(std::string_view code) noexcept;
}

namespace litrealm
{
    enum class books_filter
    {
        active,
        all,
        deleted,
    };

    enum class reading_status : uint8_t
    {
        none    = 0,
        want    = 1,
        reading = 2,
        read    = 3,
    };

    [[nodiscard]] inline std::string_view reading_status_key(const reading_status status) noexcept
    {
        switch (status)
        {
        case reading_status::none:    return "none";
        case reading_status::want:    return "want";
        case reading_status::reading: return "reading";
        case reading_status::read:    return "read";
        }
        return "none";
    }

    [[nodiscard]] inline reading_status parse_reading_status(const std::string_view text) noexcept
    {
        std::string lower;
        lower.reserve(text.size());
        for (const unsigned char c : text)
        {
            lower.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
        }
        if (lower == "want")    return reading_status::want;
        if (lower == "reading") return reading_status::reading;
        if (lower == "read")    return reading_status::read;
        return reading_status::none;
    }

    struct user_book_entry
    {
        book_item::book_id       libid{};
        std::string              fingerprint;
        bool                     favorite{};
        reading_status           status{reading_status::none};
        int8_t                   user_rating{-1};
        std::vector<std::string> shelves;
        std::string              note;
        int64_t                  updated_at{};

        [[nodiscard]] bool is_empty() const noexcept
        {
            return !favorite && status == reading_status::none && user_rating < 0
                && shelves.empty() && note.empty();
        }
    };

    struct user_library_view
    {
        uint64_t                                                      epoch{1};
        ankerl::unordered_dense::map<book_item::book_id, user_book_entry> entries;

        [[nodiscard]] const user_book_entry* find(const book_item::book_id id) const noexcept
        {
            const auto it = entries.find(id);
            return it != entries.end() ? &it->second : nullptr;
        }
    };

    enum class query_field
    {
        plain,
        author,
        title,
        series,
        lang,
        genre,
        genre_group,
        ext,
        year,
        rate,
        libid,
        size,
        fav,
        status,
        shelf,
        urate,
        has,
    };

    struct query_range
    {
        std::optional<int32_t> min;
        std::optional<int32_t> max;
        bool                   valid{};

        [[nodiscard]] bool contains(const int32_t value) const noexcept
        {
            if (!valid)
            {
                return false;
            }

            if (min && value < *min)
            {
                return false;
            }

            if (max && value > *max)
            {
                return false;
            }

            return true;
        }
    };

    struct query_u64_range
    {
        std::optional<uint64_t> min;
        std::optional<uint64_t> max;
        bool                    valid{};

        [[nodiscard]] bool contains(const uint64_t value) const noexcept
        {
            if (!valid)
            {
                return false;
            }

            if (min && value < *min)
            {
                return false;
            }

            if (max && value > *max)
            {
                return false;
            }

            return true;
        }
    };

    struct query_clause
    {
        query_field              field{query_field::plain};
        bool                     negated{};
        std::string              normalized_value;
        std::vector<std::string> tokens;
        std::vector<std::string> short_tokens;
        query_range              range;
        query_u64_range          u64_range;
        uint32_t                 libid_value{};
        bool                     has_libid{};
        bool                     bool_value{};
        bool                     has_bool{};
        reading_status           status_value{reading_status::none};
        bool                     has_status{};
    };

    struct search_branch
    {
        std::vector<query_clause> clauses;
        std::vector<std::string>  trigram_tokens;
        std::vector<uint32_t>     positive_libids;
        bool                      has_positive_metadata_filter{};
        bool                      has_positive_short_token{};

        [[nodiscard]] bool is_runnable(const bool allow_short_tokens = false) const noexcept
        {
            if (!trigram_tokens.empty() || !positive_libids.empty() || has_positive_metadata_filter)
            {
                return true;
            }
            return allow_short_tokens && has_positive_short_token;
        }
    };

    struct search_query
    {
        std::vector<search_branch> branches;
        bool                       has_any_non_space{};

        [[nodiscard]] bool is_runnable(const bool allow_short_tokens = false) const noexcept
        {
            for (const auto& branch : branches)
            {
                if (branch.is_runnable(allow_short_tokens))
                {
                    return true;
                }
            }
            return false;
        }
    };

    namespace detail
    {
        inline bool parse_i32(const std::string_view text, int32_t& value) noexcept
        {
            if (text.empty())
            {
                return false;
            }

            int32_t    parsed{};
            const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);

            if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
            {
                return false;
            }

            value = parsed;
            return true;
        }

        // Parses a binary byte size such as "512", "100k", "1.5m", "2gb" (1k=1024, 1m=1024^2, 1g=1024^3).
        inline bool parse_size_bytes(const std::string_view text, uint64_t& out) noexcept
        {
            if (text.empty())
            {
                return false;
            }

            size_t i = 0;
            while (i < text.size() && text[i] >= '0' && text[i] <= '9')
            {
                ++i;
            }

            const std::string_view int_part = text.substr(0, i);
            std::string_view       frac_part;
            if (i < text.size() && text[i] == '.')
            {
                ++i;
                const size_t frac_start = i;
                while (i < text.size() && text[i] >= '0' && text[i] <= '9')
                {
                    ++i;
                }
                frac_part = text.substr(frac_start, i - frac_start);
                if (frac_part.empty())
                {
                    return false;
                }
            }

            if (int_part.empty() && frac_part.empty())
            {
                return false;
            }

            const std::string_view suffix = text.substr(i);
            std::string            unit;
            unit.reserve(suffix.size());
            for (const unsigned char c : suffix)
            {
                unit.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
            }

            uint64_t multiplier = 1;
            if (unit.empty() || unit == "b")
            {
                multiplier = 1;
            }
            else if (unit == "k" || unit == "kb")
            {
                multiplier = uint64_t{1024};
            }
            else if (unit == "m" || unit == "mb")
            {
                multiplier = uint64_t{1024} * 1024;
            }
            else if (unit == "g" || unit == "gb")
            {
                multiplier = uint64_t{1024} * 1024 * 1024;
            }
            else
            {
                return false;
            }

            uint64_t whole = 0;
            if (!int_part.empty())
            {
                const auto res = std::from_chars(int_part.data(), int_part.data() + int_part.size(), whole);
                if (res.ec != std::errc{} || res.ptr != int_part.data() + int_part.size())
                {
                    return false;
                }
            }

            if (whole > (std::numeric_limits<uint64_t>::max)() / multiplier)
            {
                return false;
            }
            uint64_t total = whole * multiplier;

            if (!frac_part.empty())
            {
                // Cap fractional precision at 9 digits (1e9) to avoid denominator overflow while staying exact for binary units.
                const size_t digits = std::min<size_t>(frac_part.size(), 9);
                uint64_t     num    = 0;
                uint64_t     den    = 1;
                for (size_t d = 0; d < digits; ++d)
                {
                    num = num * 10 + static_cast<uint64_t>(frac_part[d] - '0');
                    den *= 10;
                }
                const uint64_t frac_bytes = (num * multiplier) / den;
                if (total > (std::numeric_limits<uint64_t>::max)() - frac_bytes)
                {
                    return false;
                }
                total += frac_bytes;
            }

            out = total;
            return true;
        }

        inline query_u64_range parse_size_range(const std::string_view text) noexcept
        {
            query_u64_range range{};
            if (text.empty())
            {
                return range;
            }

            const auto dots = text.find("..");
            if (dots == std::string_view::npos)
            {
                uint64_t single{};
                if (!parse_size_bytes(text, single))
                {
                    return range;
                }
                range.min   = single;
                range.max   = single;
                range.valid = true;
                return range;
            }

            const auto lhs = text.substr(0, dots);
            const auto rhs = text.substr(dots + 2);
            if (lhs.empty() && rhs.empty())
            {
                return range;
            }

            if (!lhs.empty())
            {
                uint64_t lo{};
                if (!parse_size_bytes(lhs, lo))
                {
                    return range;
                }
                range.min = lo;
            }

            if (!rhs.empty())
            {
                uint64_t hi{};
                if (!parse_size_bytes(rhs, hi))
                {
                    return range;
                }
                range.max = hi;
            }

            if (range.min && range.max && *range.min > *range.max)
            {
                return query_u64_range{};
            }

            range.valid = true;
            return range;
        }

        inline bool is_word_codepoint(const utf8proc_int32_t cp) noexcept
        {
            if (cp < 0)
            {
                return false;
            }
            const auto category = utf8proc_category(cp);
            return category == UTF8PROC_CATEGORY_LU || category == UTF8PROC_CATEGORY_LL
                || category == UTF8PROC_CATEGORY_LT || category == UTF8PROC_CATEGORY_LM
                || category == UTF8PROC_CATEGORY_LO || category == UTF8PROC_CATEGORY_ND
                || category == UTF8PROC_CATEGORY_NL || category == UTF8PROC_CATEGORY_NO;
        }

        inline bool is_word_boundary_before(const std::string_view text, const size_t pos) noexcept
        {
            if (pos == 0)
            {
                return true;
            }
            // Walk back to start of preceding UTF-8 codepoint.
            size_t prev = pos - 1;
            while (prev > 0 && (static_cast<unsigned char>(text[prev]) & 0xC0u) == 0x80u)
            {
                --prev;
            }
            utf8proc_int32_t cp{-1};
            const auto       step = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(text.data() + prev),
                                                     static_cast<utf8proc_ssize_t>(pos - prev),
                                                     &cp);
            if (step <= 0)
            {
                return true;
            }
            return !is_word_codepoint(cp);
        }

        inline bool is_word_boundary_after(const std::string_view text, const size_t pos) noexcept
        {
            if (pos >= text.size())
            {
                return true;
            }
            utf8proc_int32_t cp{-1};
            const auto       step = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(text.data() + pos),
                                                     static_cast<utf8proc_ssize_t>(text.size() - pos),
                                                     &cp);
            if (step <= 0)
            {
                return true;
            }
            return !is_word_codepoint(cp);
        }

        inline bool contains_short_token_at_boundary(const std::string_view haystack,
                                                     const std::string_view token,
                                                     const bool             require_end_boundary) noexcept
        {
            if (token.empty())
            {
                return false;
            }
            for (size_t p = haystack.find(token); p != std::string_view::npos; p = haystack.find(token, p + 1))
            {
                if (!is_word_boundary_before(haystack, p))
                {
                    continue;
                }
                if (require_end_boundary && !is_word_boundary_after(haystack, p + token.size()))
                {
                    continue;
                }
                return true;
            }
            return false;
        }

        inline query_range parse_query_range(const std::string_view text) noexcept
        {
            query_range range{};

            if (text.empty())
            {
                return range;
            }

            const auto dots = text.find("..");

            if (dots == std::string_view::npos)
            {
                int32_t single{};

                if (!parse_i32(text, single))
                {
                    return range;
                }

                range.min   = single;
                range.max   = single;
                range.valid = true;
                return range;
            }

            const auto lhs = text.substr(0, dots);
            const auto rhs = text.substr(dots + 2);

            if (lhs.empty() && rhs.empty())
            {
                return range;
            }

            if (!lhs.empty())
            {
                int32_t lo{};

                if (!parse_i32(lhs, lo))
                {
                    return range;
                }

                range.min = lo;
            }

            if (!rhs.empty())
            {
                int32_t hi{};

                if (!parse_i32(rhs, hi))
                {
                    return range;
                }

                range.max = hi;
            }

            if (range.min && range.max && *range.min > *range.max)
            {
                return query_range{};
            }

            range.valid = true;
            return range;
        }

        inline std::optional<query_field> parse_query_field_prefix(const std::string_view prefix) noexcept
        {
            std::string lower;
            lower.reserve(prefix.size());

            for (unsigned char c : prefix)
            {
                lower.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
            }

            if (lower == "author") return query_field::author;
            if (lower == "title") return query_field::title;
            if (lower == "series") return query_field::series;
            if (lower == "lang") return query_field::lang;
            if (lower == "genre") return query_field::genre;
            if (lower == "genre_group") return query_field::genre_group;
            if (lower == "ext") return query_field::ext;
            if (lower == "year") return query_field::year;
            if (lower == "rate") return query_field::rate;
            if (lower == "libid") return query_field::libid;
            if (lower == "size") return query_field::size;
            if (lower == "fav") return query_field::fav;
            if (lower == "status") return query_field::status;
            if (lower == "shelf") return query_field::shelf;
            if (lower == "urate") return query_field::urate;
            if (lower == "has") return query_field::has;

            return std::nullopt;
        }

        inline std::string unquote_query_value(const std::string_view raw, size_t& pos)
        {
            std::string out;

            if (pos < raw.size() && raw[pos] == '"')
            {
                ++pos;

                while (pos < raw.size())
                {
                    if (raw[pos] == '\\' && pos + 1 < raw.size())
                    {
                        out.push_back(raw[pos + 1]);
                        pos += 2;
                        continue;
                    }

                    if (raw[pos] == '"')
                    {
                        ++pos;
                        break;
                    }

                    out.push_back(raw[pos++]);
                }
            }
            else
            {
                while (pos < raw.size() && raw[pos] != ' ' && raw[pos] != '\t' && raw[pos] != '\r' && raw[pos] != '\n')
                {
                    out.push_back(raw[pos++]);
                }
            }

            return out;
        }
    }

    inline search_query parse_search_query(const std::string_view raw)
    {
        search_query query;
        query.branches.emplace_back();
        size_t pos = 0;

        while (pos < raw.size())
        {
            while (pos < raw.size() && (raw[pos] == ' ' || raw[pos] == '\t' || raw[pos] == '\r' || raw[pos] == '\n'))
            {
                ++pos;
            }

            if (pos >= raw.size())
            {
                break;
            }

            query.has_any_non_space = true;

            // Unquoted uppercase OR starts a new disjunctive branch.
            if (raw.substr(pos, 2) == "OR"
                && (pos + 2 == raw.size() || raw[pos + 2] == ' ' || raw[pos + 2] == '\t'
                    || raw[pos + 2] == '\r' || raw[pos + 2] == '\n'))
            {
                pos += 2;
                if (!query.branches.back().clauses.empty())
                {
                    query.branches.emplace_back();
                }
                continue;
            }

            auto& branch  = query.branches.back();
            bool  negated = false;

            if (raw[pos] == '-' && pos + 1 < raw.size()
                && raw[pos + 1] != ' ' && raw[pos + 1] != '\t' && raw[pos + 1] != '\r' && raw[pos + 1] != '\n')
            {
                negated = true;
                ++pos;
            }

            query_field field = query_field::plain;
            std::string value;

            if (raw[pos] == '"')
            {
                value = detail::unquote_query_value(raw, pos);
            }
            else
            {
                const size_t start = pos;

                while (pos < raw.size() && raw[pos] != ' ' && raw[pos] != '\t' && raw[pos] != '\r' && raw[pos] != '\n'
                       && raw[pos] != ':')
                {
                    ++pos;
                }

                if (pos < raw.size() && raw[pos] == ':')
                {
                    if (const auto parsed_field = detail::parse_query_field_prefix(raw.substr(start, pos - start)))
                    {
                        field = *parsed_field;
                        ++pos; // consume ':'
                        value = detail::unquote_query_value(raw, pos);
                    }
                    else
                    {
                        // Unknown prefix (e.g. "foo:bar"): keep as plain text token.
                        pos   = start;
                        value = detail::unquote_query_value(raw, pos);
                    }
                }
                else
                {
                    value = std::string{raw.substr(start, pos - start)};
                }
            }

            if (value.empty())
            {
                continue;
            }

            query_clause clause;
            clause.field   = field;
            clause.negated = negated;

            if (field == query_field::libid)
            {
                uint32_t id{};
                if (detail::parse_u32(value, id))
                {
                    clause.libid_value = id;
                    clause.has_libid   = true;
                    if (!negated)
                    {
                        branch.positive_libids.push_back(id);
                    }
                }
                branch.clauses.push_back(std::move(clause));
                continue;
            }

            if (field == query_field::size)
            {
                clause.u64_range = detail::parse_size_range(value);
                if (!negated && clause.u64_range.valid)
                {
                    branch.has_positive_metadata_filter = true;
                }
                branch.clauses.push_back(std::move(clause));
                continue;
            }

            if (field == query_field::year || field == query_field::rate || field == query_field::urate)
            {
                clause.range = detail::parse_query_range(value);

                if (!negated && clause.range.valid)
                {
                    branch.has_positive_metadata_filter = true;
                }

                branch.clauses.push_back(std::move(clause));
                continue;
            }

            if (field == query_field::fav)
            {
                const std::string lower = book_index::normalize(value);
                if (lower == "1" || lower == "true" || lower == "yes")
                {
                    clause.bool_value = true;
                    clause.has_bool   = true;
                }
                else if (lower == "0" || lower == "false" || lower == "no")
                {
                    clause.bool_value = false;
                    clause.has_bool   = true;
                }
                if (!negated && clause.has_bool)
                {
                    branch.has_positive_metadata_filter = true;
                }
                branch.clauses.push_back(std::move(clause));
                continue;
            }

            if (field == query_field::status)
            {
                const std::string lower = book_index::normalize(value);
                if (lower == "none" || lower == "want" || lower == "reading" || lower == "read")
                {
                    clause.status_value = parse_reading_status(lower);
                    clause.has_status   = true;
                    if (!negated)
                    {
                        branch.has_positive_metadata_filter = true;
                    }
                }
                branch.clauses.push_back(std::move(clause));
                continue;
            }

            if (field == query_field::has)
            {
                clause.normalized_value = book_index::normalize(value);
                if (clause.normalized_value == "note")
                {
                    if (!negated)
                    {
                        branch.has_positive_metadata_filter = true;
                    }
                }
                branch.clauses.push_back(std::move(clause));
                continue;
            }

            if (field == query_field::lang || field == query_field::genre || field == query_field::genre_group
                || field == query_field::ext || field == query_field::shelf)
            {
                std::string_view sv = value;

                if (field == query_field::ext)
                {
                    while (!sv.empty() && sv.front() == '.')
                    {
                        sv.remove_prefix(1);
                    }
                }

                clause.normalized_value = book_index::normalize(sv);

                if (!clause.normalized_value.empty())
                {
                    if (!negated)
                    {
                        branch.has_positive_metadata_filter = true;
                    }

                    branch.clauses.push_back(std::move(clause));
                }

                continue;
            }

            // Text fields: plain, author, title, series.
            clause.normalized_value = book_index::normalize(value);
            const auto all_tokens   = book_index::search_tokens(clause.normalized_value);

            for (const auto token : all_tokens)
            {
                if (book_index::codepoint_count(token) >= u8trigram::size)
                {
                    clause.tokens.emplace_back(token);

                    if (!negated)
                    {
                        branch.trigram_tokens.emplace_back(token);
                    }
                }
                else if (!token.empty())
                {
                    if (field == query_field::author)
                    {
                        // Short initials in author: are kept for verification when paired with other tokens.
                        clause.tokens.emplace_back(token);
                    }
                    clause.short_tokens.emplace_back(token);
                    if (!negated)
                    {
                        branch.has_positive_short_token = true;
                    }
                }
            }

            if (!clause.tokens.empty() || !clause.short_tokens.empty())
            {
                branch.clauses.push_back(std::move(clause));
            }
        }

        return query;
    }

    inline std::string quote_query_value(const std::string_view value)
    {
        std::string out;
        out.reserve(value.size() + 2);
        out.push_back('"');

        for (const char c : value)
        {
            if (c == '"' || c == '\\')
            {
                out.push_back('\\');
            }

            out.push_back(c);
        }

        out.push_back('"');
        return out;
    }

    struct search_options
    {
        books_filter                             filter{books_filter::active};
        const std::atomic<bool>*                 cancel{};
        bool                                     allow_short_tokens{};
        std::shared_ptr<const user_library_view> user_data;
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
            index.add(it->second);

            return {};
        }

        books search(const std::string_view u8text, const search_options options = {}) const
        {
            if (options.cancel && options.cancel->load())
            {
                return books{};
            }

            const search_query parsed = parse_search_query(u8text);

            // Ignore empty/unrunnable branches (e.g. "Толстой OR " or "Толстой OR -война") so they never
            // degenerate into matching the whole catalog.
            std::vector<const search_branch*> runnable_branches;
            runnable_branches.reserve(parsed.branches.size());
            for (const auto& branch : parsed.branches)
            {
                if (branch.is_runnable(options.allow_short_tokens))
                {
                    runnable_branches.push_back(&branch);
                }
            }

            if (runnable_branches.empty())
            {
                return books{};
            }

            std::string buffer;
            std::string normalized_text;
            std::string field_buffer;
            std::string normalized_field;

            const auto matches_text_tokens = [&](const std::string_view haystack,
                                                 const query_clause&    clause,
                                                 const bool             is_author) -> bool
            {
                bool matched = false;

                if (!clause.tokens.empty())
                {
                    for (const auto& token : clause.tokens)
                    {
                        if (is_author && book_index::codepoint_count(token) < u8trigram::size)
                        {
                            if (!detail::contains_short_token_at_boundary(haystack, token, false))
                            {
                                return false;
                            }
                        }
                        else if (haystack.find(token) == std::string_view::npos)
                        {
                            return false;
                        }
                    }
                    matched = true;
                }

                if (options.allow_short_tokens && !clause.short_tokens.empty())
                {
                    for (const auto& token : clause.short_tokens)
                    {
                        const bool require_end = !is_author && book_index::codepoint_count(token) == 1;
                        if (!detail::contains_short_token_at_boundary(haystack, token, require_end))
                        {
                            return false;
                        }
                    }
                    matched = true;
                }

                return matched;
            };

            const auto matches_clause = [&](const book_item& book, const query_clause& clause, bool& rindex_ready) -> bool
            {
                switch (clause.field)
                {
                case query_field::libid:
                    return clause.has_libid && book.unique_id == clause.libid_value;

                case query_field::size:
                    return clause.u64_range.contains(book.file.size);

                case query_field::fav:
                {
                    if (!clause.has_bool)
                    {
                        return false;
                    }
                    const auto* entry = options.user_data ? options.user_data->find(book.unique_id) : nullptr;
                    const bool  is_fav = entry && entry->favorite;
                    return is_fav == clause.bool_value;
                }

                case query_field::status:
                {
                    if (!clause.has_status)
                    {
                        return false;
                    }
                    const auto*          entry = options.user_data ? options.user_data->find(book.unique_id) : nullptr;
                    const reading_status st    = entry ? entry->status : reading_status::none;
                    return st == clause.status_value;
                }

                case query_field::shelf:
                {
                    const auto* entry = options.user_data ? options.user_data->find(book.unique_id) : nullptr;
                    if (!entry)
                    {
                        return false;
                    }
                    for (const auto& s : entry->shelves)
                    {
                        book_index::normalize_into(s, normalized_field);
                        if (normalized_field == clause.normalized_value)
                        {
                            return true;
                        }
                    }
                    return false;
                }

                case query_field::urate:
                {
                    const auto* entry = options.user_data ? options.user_data->find(book.unique_id) : nullptr;
                    if (!entry || entry->user_rating < 0)
                    {
                        return false;
                    }
                    return clause.range.contains(entry->user_rating);
                }

                case query_field::has:
                {
                    if (clause.normalized_value == "note")
                    {
                        const auto* entry = options.user_data ? options.user_data->find(book.unique_id) : nullptr;
                        return entry && !entry->note.empty();
                    }
                    return false;
                }

                case query_field::year:
                    if (!book.date.is_valid())
                    {
                        return false;
                    }
                    return clause.range.contains(static_cast<int32_t>(book.date.get().year()));

                case query_field::rate:
                    if (book.rate < 0)
                    {
                        return false;
                    }
                    return clause.range.contains(book.rate);

                case query_field::lang:
                    book_index::normalize_into(book.lang, normalized_field);
                    return normalized_field == clause.normalized_value;

                case query_field::ext:
                {
                    std::string_view ext = book.file.ext;
                    while (!ext.empty() && ext.front() == '.')
                    {
                        ext.remove_prefix(1);
                    }
                    book_index::normalize_into(ext, normalized_field);
                    return normalized_field == clause.normalized_value;
                }

                case query_field::genre:
                    for (const auto& genre : book.genres)
                    {
                        book_index::normalize_into(genre, normalized_field);
                        if (normalized_field == clause.normalized_value)
                        {
                            return true;
                        }
                    }
                    return false;

                case query_field::genre_group:
                    for (const auto& genre : book.genres)
                    {
                        const std::string_view grp = ui::genre_group_for(genre);
                        if (grp == clause.normalized_value)
                        {
                            return true;
                        }
                    }
                    return false;

                case query_field::author:
                    for (const auto& author : book.authors)
                    {
                        field_buffer.clear();
                        if (!author.last_name.empty())
                        {
                            field_buffer.append(author.last_name);
                            field_buffer.push_back(' ');
                        }
                        if (!author.first_name.empty())
                        {
                            field_buffer.append(author.first_name);
                            field_buffer.push_back(' ');
                        }
                        if (!author.middle_name.empty())
                        {
                            field_buffer.append(author.middle_name);
                        }

                        book_index::normalize_into(field_buffer, normalized_field);
                        if (matches_text_tokens(normalized_field, clause, true))
                        {
                            return true;
                        }
                    }
                    return false;

                case query_field::title:
                    book_index::normalize_into(book.title, normalized_field);
                    return matches_text_tokens(normalized_field, clause, false);

                case query_field::series:
                    if (book.series.name.empty())
                    {
                        return false;
                    }
                    book_index::normalize_into(book.series.name, normalized_field);
                    return matches_text_tokens(normalized_field, clause, false);

                case query_field::plain:
                    if (!rindex_ready)
                    {
                        book.rindex_text(buffer);
                        book_index::normalize_into(buffer, normalized_text);
                        rindex_ready = true;
                    }
                    return matches_text_tokens(normalized_text, clause, false);
                }

                return false;
            };

            const auto is_text_field = [](const query_field f) noexcept
            {
                return f == query_field::plain || f == query_field::author
                    || f == query_field::title || f == query_field::series;
            };

            const auto matches_branch = [&](const book_item& book, const search_branch& branch, bool& rindex_ready) -> bool
            {
                // Evaluate cheap metadata filters first before normalizing full rindex text.
                for (const auto& clause : branch.clauses)
                {
                    if (is_text_field(clause.field))
                    {
                        continue;
                    }
                    const bool matched = matches_clause(book, clause, rindex_ready);
                    if (clause.negated ? matched : !matched)
                    {
                        return false;
                    }
                }

                for (const auto& clause : branch.clauses)
                {
                    if (!is_text_field(clause.field))
                    {
                        continue;
                    }
                    // When allow_short_tokens is off, ignore purely short text clauses (matching historical behavior).
                    if (clause.tokens.empty() && !options.allow_short_tokens)
                    {
                        continue;
                    }
                    const bool matched = matches_clause(book, clause, rindex_ready);
                    if (clause.negated ? matched : !matched)
                    {
                        return false;
                    }
                }

                return true;
            };

            const auto matches_book = [&](const book_item& book) -> bool
            {
                if (options.filter == books_filter::active && book.is_deleted)
                {
                    return false;
                }

                if (options.filter == books_filter::deleted && !book.is_deleted)
                {
                    return false;
                }

                bool rindex_ready = false;
                for (const auto* branch : runnable_branches)
                {
                    if (matches_branch(book, *branch, rindex_ready))
                    {
                        return true;
                    }
                }
                return false;
            };

            books  result{};
            size_t checked{};

            // Every runnable branch can be narrowed via O(1) libid lookup or trigram bitmap?
            const bool all_indexed = std::ranges::all_of(runnable_branches, [](const search_branch* branch)
            {
                return !branch->positive_libids.empty() || !branch->trigram_tokens.empty();
            });

            if (all_indexed)
            {
                roaring::Roaring candidates;
                for (const auto* branch : runnable_branches)
                {
                    if (options.cancel && options.cancel->load())
                    {
                        return books{};
                    }

                    if (!branch->positive_libids.empty())
                    {
                        // Intersect multiple positive libid clauses in one branch (rare), O(1) per lookup.
                        const uint32_t first_id = branch->positive_libids.front();
                        bool           all_same = true;
                        for (const uint32_t id : branch->positive_libids)
                        {
                            if (id != first_id)
                            {
                                all_same = false;
                                break;
                            }
                        }
                        if (all_same && data.contains(first_id))
                        {
                            candidates.add(first_id);
                        }
                    }
                    else
                    {
                        std::vector<std::string_view> trigram_views;
                        trigram_views.reserve(branch->trigram_tokens.size());
                        for (const auto& token : branch->trigram_tokens)
                        {
                            trigram_views.emplace_back(token);
                        }
                        candidates |= index.search_normalized_tokens_bitmap(trigram_views, options.cancel);
                    }
                }

                if (candidates.isEmpty())
                {
                    return books{};
                }

                book_index::book_ids ids;
                ids.resize(candidates.cardinality());
                candidates.toUint32Array(ids.data());

                for (const auto book_id : ids)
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

                    if (matches_book(it->second))
                    {
                        result.emplace_back(it->second);
                    }
                }
            }
            else
            {
                for (const auto& [id, book] : data)
                {
                    if (((++checked & 0xFFu) == 0) && options.cancel && options.cancel->load())
                    {
                        return books{};
                    }

                    if (matches_book(book))
                    {
                        result.emplace_back(book);
                    }
                }
            }

            return result;
        }
    };
}
