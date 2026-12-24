#include "pch.hpp"

#include "catalog_facets.hpp"

#include "ui/Genres.hpp"

#include <algorithm>

namespace litrealm
{
    namespace
    {
        bool book_passes_filter(const book_item& book, const books_filter filter) noexcept
        {
            if (filter == books_filter::active && book.is_deleted) return false;
            if (filter == books_filter::deleted && !book.is_deleted) return false;
            return true;
        }

        std::string ascii_lower_trim(std::string_view sv)
        {
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
            {
                sv.remove_prefix(1);
            }
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
            {
                sv.remove_suffix(1);
            }
            std::string out;
            out.reserve(sv.size());
            for (const unsigned char c : sv)
            {
                out.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
            }
            return out;
        }

        void sort_by_count_desc(std::vector<facet_count_entry>& entries)
        {
            std::ranges::sort(entries, [](const facet_count_entry& a, const facet_count_entry& b)
            {
                if (a.count != b.count) return a.count > b.count;
                return a.key < b.key;
            });
        }

        std::string_view trim_sv(std::string_view sv) noexcept
        {
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
            {
                sv.remove_prefix(1);
            }
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
            {
                sv.remove_suffix(1);
            }
            return sv;
        }

        // Splits a raw query on top-level unquoted uppercase OR tokens (preserving exact text of each branch).
        std::vector<std::string_view> split_top_level_or(const std::string_view raw)
        {
            std::vector<std::string_view> branches;
            bool                          in_quotes  = false;
            size_t                        branch_pos = 0;

            for (size_t i = 0; i < raw.size(); ++i)
            {
                const char c = raw[i];
                if (in_quotes)
                {
                    if (c == '\\' && i + 1 < raw.size())
                    {
                        ++i;
                    }
                    else if (c == '"')
                    {
                        in_quotes = false;
                    }
                    continue;
                }

                if (c == '"')
                {
                    in_quotes = true;
                    continue;
                }

                if (c == 'O' && i + 1 < raw.size() && raw[i + 1] == 'R')
                {
                    const bool left_ws  = (i == 0 || raw[i - 1] == ' ' || raw[i - 1] == '\t' || raw[i - 1] == '\r' || raw[i - 1] == '\n');
                    const bool right_ws = (i + 2 == raw.size() || raw[i + 2] == ' ' || raw[i + 2] == '\t' || raw[i + 2] == '\r' || raw[i + 2] == '\n');
                    if (left_ws && right_ws)
                    {
                        const auto part = trim_sv(raw.substr(branch_pos, i - branch_pos));
                        if (!part.empty())
                        {
                            branches.push_back(part);
                        }
                        i += 1;
                        branch_pos = i + 1;
                    }
                }
            }

            const auto tail = trim_sv(raw.substr(branch_pos));
            if (!tail.empty())
            {
                branches.push_back(tail);
            }
            return branches;
        }
    }

    low_cardinality_facets build_low_cardinality_facets(const book_collection&   collection,
                                                        const books_filter       filter,
                                                        const std::atomic<bool>* cancel)
    {
        low_cardinality_facets out;

        ankerl::unordered_dense::map<std::string, uint32_t> genre_counts;
        ankerl::unordered_dense::map<std::string, uint32_t> group_book_counts;
        ankerl::unordered_dense::map<std::string, uint32_t> lang_counts;
        ankerl::unordered_dense::map<std::string, uint32_t> fmt_counts;

        std::vector<std::string_view> seen_groups_for_book;
        std::vector<std::string>      seen_genres_for_book;

        size_t checked = 0;
        for (const auto& [id, book] : collection.data)
        {
            if (((++checked & 0x3FFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
            {
                return {};
            }
            if (!book_passes_filter(book, filter))
            {
                continue;
            }

            // Languages.
            if (!book.lang.empty())
            {
                std::string lang = ascii_lower_trim(book.lang);
                if (!lang.empty())
                {
                    ++lang_counts[lang];
                }
            }

            // Formats.
            {
                std::string_view ext = book.file.ext;
                while (!ext.empty() && ext.front() == '.')
                {
                    ext.remove_prefix(1);
                }
                std::string fmt = ascii_lower_trim(ext);
                if (!fmt.empty())
                {
                    ++fmt_counts[fmt];
                }
            }

            // Genres & distinct book counts per group.
            if (!book.genres.empty())
            {
                seen_groups_for_book.clear();
                seen_genres_for_book.clear();

                for (const auto& raw_genre : book.genres)
                {
                    std::string code = ascii_lower_trim(raw_genre);
                    if (code.empty())
                    {
                        continue;
                    }
                    if (std::ranges::find(seen_genres_for_book, code) == seen_genres_for_book.end())
                    {
                        seen_genres_for_book.push_back(code);
                        ++genre_counts[code];
                    }
                    const std::string_view grp = ui::genre_group_for(code);
                    if (std::ranges::find(seen_groups_for_book, grp) == seen_groups_for_book.end())
                    {
                        seen_groups_for_book.push_back(grp);
                        ++group_book_counts[std::string{grp}];
                    }
                }
            }
        }

        // Assemble genre groups in canonical order from ui::all_genre_groups().
        ankerl::unordered_dense::map<std::string, size_t> grp_idx;
        for (const auto& gdef : ui::all_genre_groups())
        {
            const auto git = group_book_counts.find(std::string{gdef.id});
            if (git == group_book_counts.end() || git->second == 0)
            {
                continue;
            }
            grp_idx.emplace(std::string{gdef.id}, out.genre_groups.size());
            out.genre_groups.push_back(genre_facet_group{
                .group_id    = std::string{gdef.id},
                .total_count = git->second,
                .subgenres   = {},
            });
        }

        for (const auto& [code, cnt] : genre_counts)
        {
            const std::string grp{ui::genre_group_for(code)};
            if (const auto it = grp_idx.find(grp); it != grp_idx.end())
            {
                out.genre_groups[it->second].subgenres.push_back(facet_count_entry{
                    .key     = code,
                    .display = code,
                    .count   = cnt,
                });
            }
        }

        for (auto& g : out.genre_groups)
        {
            sort_by_count_desc(g.subgenres);
        }

        out.languages.reserve(lang_counts.size());
        for (const auto& [k, cnt] : lang_counts)
        {
            out.languages.push_back(facet_count_entry{.key = k, .display = k, .count = cnt});
        }
        sort_by_count_desc(out.languages);

        out.formats.reserve(fmt_counts.size());
        for (const auto& [k, cnt] : fmt_counts)
        {
            std::string up = k;
            for (char& c : up)
            {
                if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            }
            out.formats.push_back(facet_count_entry{.key = k, .display = std::move(up), .count = cnt});
        }
        sort_by_count_desc(out.formats);

        return out;
    }

    user_library_facets build_user_library_facets(const book_collection&   collection,
                                                  const user_library_view* user_view,
                                                  const books_filter       filter)
    {
        user_library_facets out;
        if (!user_view)
        {
            return out;
        }

        ankerl::unordered_dense::map<std::string, uint32_t> shelf_counts;

        for (const auto& [id, entry] : user_view->entries)
        {
            const auto bit = collection.data.find(id);
            if (bit == collection.data.end() || !book_passes_filter(bit->second, filter))
            {
                continue;
            }
            if (entry.favorite) ++out.favorites;
            switch (entry.status)
            {
            case reading_status::want:    ++out.want; break;
            case reading_status::reading: ++out.reading; break;
            case reading_status::read:    ++out.read; break;
            case reading_status::none:    break;
            }
            if (!entry.note.empty()) ++out.with_notes;
            for (const auto& s : entry.shelves)
            {
                ++shelf_counts[s];
            }
        }

        out.shelves.reserve(shelf_counts.size());
        for (const auto& [shelf, cnt] : shelf_counts)
        {
            out.shelves.push_back(facet_count_entry{.key = shelf, .display = shelf, .count = cnt});
        }
        std::ranges::sort(out.shelves, [](const facet_count_entry& a, const facet_count_entry& b)
        {
            return a.display < b.display;
        });

        return out;
    }

    std::vector<facet_count_entry> build_author_facets(const book_collection&   collection,
                                                       const books_filter       filter,
                                                       const std::atomic<bool>* cancel)
    {
        struct acc
        {
            std::string display;
            uint32_t    count{};
        };

        ankerl::unordered_dense::map<std::string, acc> map;
        map.reserve(std::min<size_t>(collection.data.size() / 4 + 64, 150000));

        std::string              norm;
        std::vector<std::string> seen_for_book;
        size_t                   checked = 0;

        for (const auto& [id, book] : collection.data)
        {
            if (((++checked & 0x3FFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
            {
                return {};
            }
            if (!book_passes_filter(book, filter))
            {
                continue;
            }

            seen_for_book.clear();
            for (const auto& author : book.authors)
            {
                const std::string full = author.full_name();
                if (full.empty())
                {
                    continue;
                }
                book_index::normalize_into(full, norm);
                if (norm.empty())
                {
                    continue;
                }
                if (std::ranges::find(seen_for_book, norm) != seen_for_book.end())
                {
                    continue;
                }
                seen_for_book.push_back(norm);

                auto [it, inserted] = map.try_emplace(norm, acc{.display = full, .count = 1});
                if (!inserted)
                {
                    ++it->second.count;
                }
            }
        }

        std::vector<facet_count_entry> out;
        out.reserve(map.size());
        for (auto& [k, v] : map)
        {
            out.push_back(facet_count_entry{.key = k, .display = std::move(v.display), .count = v.count});
        }
        sort_by_count_desc(out);
        return out;
    }

    std::vector<facet_count_entry> build_series_facets(const book_collection&   collection,
                                                       const books_filter       filter,
                                                       const std::atomic<bool>* cancel)
    {
        struct acc
        {
            std::string display;
            uint32_t    count{};
        };

        ankerl::unordered_dense::map<std::string, acc> map;
        map.reserve(std::min<size_t>(collection.data.size() / 6 + 64, 100000));

        std::string norm;
        size_t      checked = 0;

        for (const auto& [id, book] : collection.data)
        {
            if (((++checked & 0x3FFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
            {
                return {};
            }
            if (!book_passes_filter(book, filter) || book.series.name.empty())
            {
                continue;
            }

            book_index::normalize_into(book.series.name, norm);
            if (norm.empty())
            {
                continue;
            }

            auto [it, inserted] = map.try_emplace(norm, acc{.display = book.series.name, .count = 1});
            if (!inserted)
            {
                ++it->second.count;
            }
        }

        std::vector<facet_count_entry> out;
        out.reserve(map.size());
        for (auto& [k, v] : map)
        {
            out.push_back(facet_count_entry{.key = k, .display = std::move(v.display), .count = v.count});
        }
        sort_by_count_desc(out);
        return out;
    }

    std::string apply_facet_clause(const std::string_view current_query,
                                   const std::string_view clause,
                                   const facet_click_mode mode)
    {
        const auto trimmed_clause = trim_sv(clause);
        if (trimmed_clause.empty())
        {
            return std::string{trim_sv(current_query)};
        }

        std::string effective;
        if (mode == facet_click_mode::append_negate)
        {
            effective.reserve(trimmed_clause.size() + 1);
            if (!trimmed_clause.starts_with('-'))
            {
                effective.push_back('-');
            }
            effective.append(trimmed_clause);
        }
        else
        {
            effective = std::string{trimmed_clause};
        }

        const auto trimmed_cur = trim_sv(current_query);
        if (mode == facet_click_mode::replace || trimmed_cur.empty())
        {
            return effective;
        }

        const auto branches = split_top_level_or(trimmed_cur);
        if (branches.size() <= 1)
        {
            return std::string{trimmed_cur} + " " + effective;
        }

        // Distribute appended clause cleanly across every top-level OR branch.
        std::string out;
        for (size_t i = 0; i < branches.size(); ++i)
        {
            if (i > 0)
            {
                out.append(" OR ");
            }
            out.append(branches[i]);
            out.push_back(' ');
            out.append(effective);
        }
        return out;
    }
}
