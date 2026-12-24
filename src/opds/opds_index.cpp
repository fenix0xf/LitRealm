#include "pch.hpp"

#include "opds/opds_index.hpp"

#include "ui/Genres.hpp"

#include <algorithm>
#include <limits>
#include <numeric>

namespace litrealm::opds
{
    namespace
    {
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

        // Extracts the first `max_cps` Unicode word/visible codepoints from a normalized string as UTF-8.
        std::string utf8_prefix_codepoints(const std::string_view text, const size_t max_cps)
        {
            std::string out;
            size_t      cps = 0;
            for (size_t pos = 0; pos < text.size() && cps < max_cps;)
            {
                utf8proc_int32_t cp{-1};
                const auto       step = utf8proc_iterate(
                    reinterpret_cast<const utf8proc_uint8_t*>(text.data() + pos),
                    static_cast<utf8proc_ssize_t>(text.size() - pos),
                    &cp);
                if (step <= 0 || cp < 0)
                {
                    ++pos;
                    continue;
                }
                if (cp == ' ' && cps == 0)
                {
                    pos += static_cast<size_t>(step);
                    continue;
                }
                if (cp == ' ')
                {
                    break;
                }
                out.append(text.data() + pos, static_cast<size_t>(step));
                ++cps;
                pos += static_cast<size_t>(step);
            }
            return out.empty() ? std::string{"#"} : out;
        }

        void trim_spaces_in_place(std::string& s)
        {
            size_t b = 0;
            while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n'))
            {
                ++b;
            }
            size_t e = s.size();
            while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n'))
            {
                --e;
            }
            if (b > 0 || e < s.size())
            {
                s = s.substr(b, e - b);
            }
        }

        // Builds flat CSR buckets + items from `(bucket_id, book_id)` postings in 2 linear passes (zero per-bucket vectors).
        bool finalize_csr(std::vector<csr_bucket>&                        buckets,
                          const std::vector<std::pair<uint32_t, uint32_t>>& postings,
                          std::vector<book_item::book_id>&                items,
                          const std::atomic<bool>*                        cancel)
        {
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return false;
            }
            // Sort buckets by normalized key and remap old bucket index -> sorted bucket index.
            std::vector<uint32_t> order(buckets.size());
            std::iota(order.begin(), order.end(), 0u);
            std::ranges::sort(order, [&](const uint32_t a, const uint32_t b)
            {
                return buckets[a].key < buckets[b].key;
            });

            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return false;
            }

            std::vector<uint32_t>   old_to_new(buckets.size());
            std::vector<csr_bucket> sorted_buckets;
            sorted_buckets.reserve(buckets.size());

            uint32_t running_offset = 0;
            for (uint32_t new_idx = 0; new_idx < order.size(); ++new_idx)
            {
                const uint32_t old_idx = order[new_idx];
                old_to_new[old_idx]    = new_idx;
                auto b                 = std::move(buckets[old_idx]);
                b.offset               = running_offset;
                running_offset += b.count;
                sorted_buckets.push_back(std::move(b));
            }
            buckets = std::move(sorted_buckets);

            items.resize(running_offset);
            std::vector<uint32_t> write_pos(buckets.size());
            for (size_t i = 0; i < buckets.size(); ++i)
            {
                write_pos[i] = buckets[i].offset;
            }

            size_t copied = 0;
            for (const auto& [old_bid, book_id] : postings)
            {
                if (((++copied & 0x3FFFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
                {
                    return false;
                }
                const uint32_t new_bid = old_to_new[old_bid];
                items[write_pos[new_bid]++] = book_id;
            }
            return true;
        }

        void build_prefix_buckets(const std::vector<csr_bucket>&                               buckets,
                                  std::vector<prefix_bucket>&                                  out_1,
                                  ankerl::unordered_dense::map<std::string, std::vector<prefix_bucket>>& out_2)
        {
            out_1.clear();
            out_2.clear();
            if (buckets.empty())
            {
                return;
            }

            uint32_t start = 0;
            while (start < buckets.size())
            {
                const std::string p1  = utf8_prefix_codepoints(buckets[start].key, 1);
                uint32_t          end = start + 1;
                while (end < buckets.size() && utf8_prefix_codepoints(buckets[end].key, 1) == p1)
                {
                    ++end;
                }

                const uint32_t count = end - start;
                const bool     drill = count > opds_index::drilldown_threshold;
                out_1.push_back(prefix_bucket{
                    .prefix          = p1,
                    .bucket_begin    = start,
                    .bucket_count    = count,
                    .has_subprefixes = drill,
                });

                if (drill)
                {
                    std::vector<prefix_bucket> sub;
                    uint32_t                   s = start;
                    while (s < end)
                    {
                        const std::string p2 = utf8_prefix_codepoints(buckets[s].key, 2);
                        uint32_t          e  = s + 1;
                        while (e < end && utf8_prefix_codepoints(buckets[e].key, 2) == p2)
                        {
                            ++e;
                        }
                        sub.push_back(prefix_bucket{
                            .prefix          = p2,
                            .bucket_begin    = s,
                            .bucket_count    = e - s,
                            .has_subprefixes = false,
                        });
                        s = e;
                    }
                    out_2.emplace(p1, std::move(sub));
                }

                start = end;
            }
        }
    }

    opds_index build_opds_index(const book_collection& collection, const std::atomic<bool>* cancel)
    {
        opds_index idx;
        if (collection.data.empty())
        {
            return idx;
        }

        const size_t approx = collection.data.size();

        struct recent_sort_entry
        {
            int32_t            days{std::numeric_limits<int32_t>::min()};
            book_item::book_id id{};
        };

        std::vector<recent_sort_entry> recent_entries;
        recent_entries.reserve(approx);

        ankerl::unordered_dense::map<std::string, uint32_t> genre_map;
        ankerl::unordered_dense::map<std::string, uint32_t> group_counts;
        ankerl::unordered_dense::map<std::string, uint32_t> author_map;
        ankerl::unordered_dense::map<std::string, uint32_t> series_map;
        author_map.reserve(std::min<size_t>(approx / 4 + 64, 150000));
        series_map.reserve(std::min<size_t>(approx / 6 + 64, 100000));

        std::vector<std::pair<uint32_t, uint32_t>> genre_postings;
        std::vector<std::pair<uint32_t, uint32_t>> author_postings;
        std::vector<std::pair<uint32_t, uint32_t>> series_postings;
        genre_postings.reserve(approx);
        author_postings.reserve(approx);
        series_postings.reserve(approx / 2);

        std::string                   norm;
        std::vector<uint32_t>         seen_ids;
        std::vector<std::string_view> seen_groups;
        size_t                        checked = 0;

        for (const auto& [id, book] : collection.data)
        {
            if (((++checked & 0x3FFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
            {
                return {};
            }
            if (book.is_deleted)
            {
                continue;
            }

            ++idx.active_book_count;
            recent_entries.push_back(recent_sort_entry{
                .days = book.date.is_valid()
                            ? static_cast<int32_t>(book.date.sys_days().time_since_epoch().count())
                            : std::numeric_limits<int32_t>::min(),
                .id   = id,
            });

            // Genres.
            if (!book.genres.empty())
            {
                seen_ids.clear();
                seen_groups.clear();
                for (const auto& raw_g : book.genres)
                {
                    std::string code = ascii_lower_trim(raw_g);
                    if (code.empty()) continue;

                    auto [it, inserted] = genre_map.try_emplace(code, static_cast<uint32_t>(idx.genre_buckets.size()));
                    if (inserted)
                    {
                        idx.genre_buckets.push_back(csr_bucket{.key = code, .display = code, .offset = 0, .count = 0});
                    }
                    const uint32_t bid = it->second;
                    if (std::ranges::find(seen_ids, bid) == seen_ids.end())
                    {
                        seen_ids.push_back(bid);
                        ++idx.genre_buckets[bid].count;
                        genre_postings.emplace_back(bid, id);
                    }

                    const std::string_view grp = ui::genre_group_for(code);
                    if (std::ranges::find(seen_groups, grp) == seen_groups.end())
                    {
                        seen_groups.push_back(grp);
                        ++group_counts[std::string{grp}];
                    }
                }
            }

            // Authors.
            if (!book.authors.empty())
            {
                seen_ids.clear();
                for (const auto& author : book.authors)
                {
                    const std::string full = author.full_name();
                    if (full.empty()) continue;
                    book_index::normalize_into(full, norm);
                    trim_spaces_in_place(norm);
                    if (norm.empty()) continue;

                    auto [it, inserted] = author_map.try_emplace(norm, static_cast<uint32_t>(idx.author_buckets.size()));
                    if (inserted)
                    {
                        idx.author_buckets.push_back(csr_bucket{.key = norm, .display = full, .offset = 0, .count = 0});
                    }
                    const uint32_t bid = it->second;
                    if (std::ranges::find(seen_ids, bid) == seen_ids.end())
                    {
                        seen_ids.push_back(bid);
                        ++idx.author_buckets[bid].count;
                        author_postings.emplace_back(bid, id);
                    }
                }
            }

            // Series.
            if (!book.series.name.empty())
            {
                book_index::normalize_into(book.series.name, norm);
                trim_spaces_in_place(norm);
                if (!norm.empty())
                {
                    auto [it, inserted] = series_map.try_emplace(norm, static_cast<uint32_t>(idx.series_buckets.size()));
                    if (inserted)
                    {
                        idx.series_buckets.push_back(
                            csr_bucket{.key = norm, .display = book.series.name, .offset = 0, .count = 0});
                    }
                    const uint32_t bid = it->second;
                    ++idx.series_buckets[bid].count;
                    series_postings.emplace_back(bid, id);
                }
            }
        }

        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return {};
        }

        // Finalize CSR arrays with cooperative cancellation.
        if (!finalize_csr(idx.genre_buckets, genre_postings, idx.genre_items, cancel)
            || !finalize_csr(idx.author_buckets, author_postings, idx.author_items, cancel)
            || !finalize_csr(idx.series_buckets, series_postings, idx.series_items, cancel))
        {
            return {};
        }

        // Sort series items by num_in_series then title/id without hashing inside sort comparators.
        struct series_sort_entry
        {
            uint32_t           num{};
            std::string_view   title;
            book_item::book_id id{};
        };
        std::vector<series_sort_entry> series_scratch;
        size_t                         series_checked = 0;
        for (const auto& sb : idx.series_buckets)
        {
            if (((++series_checked & 0x3FFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
            {
                return {};
            }
            if (sb.count <= 1) continue;
            auto span = std::span<book_item::book_id>{idx.series_items}.subspan(sb.offset, sb.count);
            series_scratch.clear();
            series_scratch.reserve(span.size());
            for (const auto bid : span)
            {
                const auto& b = collection.data.at(bid);
                series_scratch.push_back(series_sort_entry{
                    .num   = b.series.num_in_series,
                    .title = b.title,
                    .id    = bid,
                });
            }
            std::ranges::sort(series_scratch, [](const series_sort_entry& a, const series_sort_entry& b)
            {
                if (a.num != b.num)
                {
                    if (a.num == 0) return false;
                    if (b.num == 0) return true;
                    return a.num < b.num;
                }
                if (a.title != b.title) return a.title < b.title;
                return a.id < b.id;
            });
            for (size_t i = 0; i < span.size(); ++i)
            {
                span[i] = series_scratch[i].id;
            }
        }

        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return {};
        }

        // Sort recent books by date DESC, then unique_id DESC (zero hash lookups inside sort).
        std::ranges::sort(recent_entries, [](const recent_sort_entry& a, const recent_sort_entry& b)
        {
            if (a.days != b.days) return a.days > b.days;
            return a.id > b.id;
        });
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return {};
        }
        idx.recent_books.reserve(recent_entries.size());
        for (const auto& e : recent_entries)
        {
            idx.recent_books.push_back(e.id);
        }

        // Build genre lookup & grouped hierarchy.
        idx.genre_lookup.reserve(idx.genre_buckets.size());
        ankerl::unordered_dense::map<std::string, size_t> group_pos;

        for (const auto& gdef : ui::all_genre_groups())
        {
            const auto git = group_counts.find(std::string{gdef.id});
            if (git == group_counts.end() || git->second == 0) continue;
            group_pos.emplace(std::string{gdef.id}, idx.genre_groups.size());
            idx.genre_groups.push_back(opds_genre_group{
                .group_id         = std::string{gdef.id},
                .total_books      = git->second,
                .subgenre_indices = {},
            });
        }

        for (size_t i = 0; i < idx.genre_buckets.size(); ++i)
        {
            idx.genre_lookup.emplace(idx.genre_buckets[i].key, i);
            const std::string grp{ui::genre_group_for(idx.genre_buckets[i].key)};
            if (const auto it = group_pos.find(grp); it != group_pos.end())
            {
                idx.genre_groups[it->second].subgenre_indices.push_back(i);
            }
        }

        for (auto& g : idx.genre_groups)
        {
            std::ranges::sort(g.subgenre_indices, [&](const size_t a, const size_t b)
            {
                if (idx.genre_buckets[a].count != idx.genre_buckets[b].count)
                {
                    return idx.genre_buckets[a].count > idx.genre_buckets[b].count;
                }
                return idx.genre_buckets[a].key < idx.genre_buckets[b].key;
            });
        }

        // Build 1-letter -> 2-letter prefix drill-down buckets.
        build_prefix_buckets(idx.author_buckets, idx.author_prefixes_1, idx.author_prefixes_2);
        build_prefix_buckets(idx.series_buckets, idx.series_prefixes_1, idx.series_prefixes_2);

        return idx;
    }
}
