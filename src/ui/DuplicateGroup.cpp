#include "pch.hpp"

#include "ui/DuplicateGroup.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace ui
{
    namespace
    {
        int format_priority(const litrealm::book_item& book) noexcept
        {
            std::string_view ext = book.file.ext;
            while (!ext.empty() && ext.front() == '.')
            {
                ext.remove_prefix(1);
            }

            std::string lower;
            lower.reserve(ext.size());
            for (const unsigned char c : ext)
            {
                lower.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
            }

            if (lower == "fb2" || lower == "fb2.zip")
            {
                return 3;
            }
            if (lower == "zip")
            {
                // Detect *.fb2.zip stored as name="foo.fb2", ext="zip".
                std::string_view n = book.file.name;
                if (n.size() >= 4)
                {
                    const auto tail = n.substr(n.size() - 4);
                    if ((tail[0] == '.')
                        && (tail[1] == 'f' || tail[1] == 'F')
                        && (tail[2] == 'b' || tail[2] == 'B')
                        && (tail[3] == '2'))
                    {
                        return 3;
                    }
                }
            }
            if (lower == "epub" || lower == "kepub.epub")
            {
                return 2;
            }
            return 1;
        }

        // Extracts the first Unicode word codepoint (already normalized UTF-8) as a string_view.
        std::string_view first_word_initial(const std::string_view normalized) noexcept
        {
            for (size_t pos = 0; pos < normalized.size();)
            {
                utf8proc_int32_t cp{-1};
                const auto       step = utf8proc_iterate(
                    reinterpret_cast<const utf8proc_uint8_t*>(normalized.data() + pos),
                    static_cast<utf8proc_ssize_t>(normalized.size() - pos),
                    &cp);
                if (step <= 0 || cp < 0)
                {
                    ++pos;
                    continue;
                }
                if (litrealm::detail::is_word_codepoint(cp))
                {
                    return normalized.substr(pos, static_cast<size_t>(step));
                }
                pos += static_cast<size_t>(step);
            }
            return {};
        }

        void append_ascii_lower(std::string& dst, const std::string_view src)
        {
            for (const unsigned char c : src)
            {
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
                dst.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
            }
        }
    }

    bool is_better_canonical_edition(const litrealm::book_item& lhs, const litrealm::book_item& rhs) noexcept
    {
        // 1. Active beats deleted.
        if (lhs.is_deleted != rhs.is_deleted)
        {
            return !lhs.is_deleted;
        }

        // 2. Higher library rating (0..5; -1 lowest).
        if (lhs.rate != rhs.rate)
        {
            return lhs.rate > rhs.rate;
        }

        // 3. Newer valid date.
        const bool lhs_date = lhs.date.is_valid();
        const bool rhs_date = rhs.date.is_valid();
        if (lhs_date != rhs_date)
        {
            return lhs_date;
        }
        if (lhs_date && lhs.date.sys_days() != rhs.date.sys_days())
        {
            return lhs.date.sys_days() > rhs.date.sys_days();
        }

        // 4. Preferred native format (fb2/fb2.zip > epub > other).
        const int lhs_fmt = format_priority(lhs);
        const int rhs_fmt = format_priority(rhs);
        if (lhs_fmt != rhs_fmt)
        {
            return lhs_fmt > rhs_fmt;
        }

        // 5. Larger file size.
        if (lhs.file.size != rhs.file.size)
        {
            return lhs.file.size > rhs.file.size;
        }

        // 6. Higher unique_id as deterministic tie-breaker.
        return lhs.unique_id > rhs.unique_id;
    }

    duplicate_group_result group_duplicates(const std::span<const litrealm::book_item* const> books,
                                            const std::atomic<bool>*                          cancel)
    {
        duplicate_group_result out;
        if (books.empty())
        {
            return out;
        }

        struct group_slot
        {
            const litrealm::book_item*              canonical{};
            std::vector<const litrealm::book_item*> extras; // allocated only when group has > 1 book
        };

        std::vector<group_slot> groups;
        groups.reserve(books.size());

        ankerl::unordered_dense::map<std::string, size_t> key_to_group;
        key_to_group.reserve(books.size());

        std::string norm_last;
        std::string norm_first;
        std::string norm_title;
        std::string key;

        for (size_t i = 0; i < books.size(); ++i)
        {
            if (((i & 0x3FFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
            {
                return {};
            }

            const auto* book = books[i];
            if (!book)
            {
                continue;
            }

            norm_last.clear();
            norm_first.clear();
            norm_title.clear();

            if (!book->authors.empty())
            {
                litrealm::book_index::normalize_into(book->authors.front().last_name, norm_last);
                litrealm::book_index::normalize_into(book->authors.front().first_name, norm_first);
            }
            litrealm::book_index::normalize_into(book->title, norm_title);

            // Missing author or missing title: never collapse with other books.
            const bool has_author = !norm_last.empty() || !norm_first.empty();
            if (!has_author || norm_title.empty())
            {
                groups.push_back(group_slot{.canonical = book});
                continue;
            }

            const std::string_view first_init = first_word_initial(norm_first);

            key.clear();
            key.reserve(norm_last.size() + first_init.size() + norm_title.size() + book->lang.size() + 3);
            key.append(norm_last);
            key.push_back('\x1F');
            key.append(first_init);
            key.push_back('\x1F');
            key.append(norm_title);
            key.push_back('\x1F');
            append_ascii_lower(key, book->lang);

            auto [it, inserted] = key_to_group.try_emplace(key, groups.size());
            if (inserted)
            {
                groups.push_back(group_slot{.canonical = book});
            }
            else
            {
                auto& slot = groups[it->second];
                if (is_better_canonical_edition(*book, *slot.canonical))
                {
                    slot.extras.push_back(slot.canonical);
                    slot.canonical = book;
                }
                else
                {
                    slot.extras.push_back(book);
                }
            }
        }

        out.canonical_books.reserve(groups.size());
        for (auto& slot : groups)
        {
            out.canonical_books.push_back(slot.canonical);
            if (!slot.extras.empty())
            {
                out.hidden_count += slot.extras.size();
                std::vector<const litrealm::book_item*> all;
                all.reserve(slot.extras.size() + 1);
                all.push_back(slot.canonical);
                all.insert(all.end(), slot.extras.begin(), slot.extras.end());
                std::ranges::sort(all, [](const litrealm::book_item* a, const litrealm::book_item* b)
                {
                    return is_better_canonical_edition(*a, *b);
                });
                out.edition_groups.emplace(slot.canonical->unique_id, std::move(all));
            }
        }

        return out;
    }
}
