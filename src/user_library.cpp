#include "pch.hpp"

#include "user_library.hpp"

#include "fs_atomic.hpp"
#include "json_lite.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <unordered_set>

namespace litrealm
{
    namespace
    {
        bool is_ascii_digit(const char c) noexcept
        {
            return c >= '0' && c <= '9';
        }

        std::string_view trim_ws_sv(std::string_view sv) noexcept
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

        bool is_date_stamp_token(std::string_view sv) noexcept
        {
            sv = trim_ws_sv(sv);
            if (sv.size() >= 2 && ((sv.front() == '(' && sv.back() == ')') || (sv.front() == '[' && sv.back() == ']')))
            {
                sv.remove_prefix(1);
                sv.remove_suffix(1);
                sv = trim_ws_sv(sv);
            }

            // YYYYMMDD (8 digits)
            if (sv.size() == 8 && std::ranges::all_of(sv, is_ascii_digit))
            {
                return true;
            }
            // YYYY-MM-DD, YYYY_MM_DD, YYYY.MM.DD (10 chars)
            if (sv.size() == 10
                && is_ascii_digit(sv[0]) && is_ascii_digit(sv[1]) && is_ascii_digit(sv[2]) && is_ascii_digit(sv[3])
                && (sv[4] == '-' || sv[4] == '_' || sv[4] == '.')
                && is_ascii_digit(sv[5]) && is_ascii_digit(sv[6])
                && sv[7] == sv[4]
                && is_ascii_digit(sv[8]) && is_ascii_digit(sv[9]))
            {
                return true;
            }
            // YYYYMM (6 digits starting with 19 or 20)
            if (sv.size() == 6 && std::ranges::all_of(sv, is_ascii_digit)
                && ((sv[0] == '1' && sv[1] == '9') || (sv[0] == '2' && sv[1] == '0')))
            {
                return true;
            }
            return false;
        }

        std::string strip_trailing_date_stamps(std::string_view text)
        {
            text = trim_ws_sv(text);
            while (!text.empty())
            {
                // Find the last separator token boundary.
                size_t sep = text.find_last_of(" \t_-.");
                if (sep == std::string_view::npos)
                {
                    break;
                }
                // Handle 10-char hyphenated/dotted/underscored date stamps at the end.
                if (text.size() >= 10 && is_date_stamp_token(text.substr(text.size() - 10)))
                {
                    const size_t cut = text.size() - 10;
                    if (cut == 0 || text[cut - 1] == ' ' || text[cut - 1] == '_' || text[cut - 1] == '-' || text[cut - 1] == '.')
                    {
                        text = text.substr(0, cut);
                        while (!text.empty() && (text.back() == ' ' || text.back() == '_' || text.back() == '-' || text.back() == '.'))
                        {
                            text.remove_suffix(1);
                        }
                        continue;
                    }
                }
                const auto tail = text.substr(sep + 1);
                if (is_date_stamp_token(tail))
                {
                    text = text.substr(0, sep);
                    while (!text.empty() && (text.back() == ' ' || text.back() == '_' || text.back() == '-' || text.back() == '.'))
                    {
                        text.remove_suffix(1);
                    }
                    continue;
                }
                break;
            }
            return std::string{trim_ws_sv(text)};
        }

        bool is_legacy_unknown_collection(std::string_view name)
        {
            const std::string norm = book_index::normalize(name);
            return norm == "unknown collection info" || norm == "неизвестная коллекция";
        }

        void normalize_shelves(std::vector<std::string>& shelves)
        {
            std::vector<std::string> clean;
            clean.reserve(shelves.size());
            std::unordered_set<std::string> seen;

            for (auto& s : shelves)
            {
                const auto trimmed = trim_ws_sv(s);
                if (trimmed.empty())
                {
                    continue;
                }
                std::string norm = book_index::normalize(trimmed);
                if (norm.empty() || !seen.insert(std::move(norm)).second)
                {
                    continue;
                }
                clean.emplace_back(trimmed);
            }

            std::ranges::sort(clean);
            shelves = std::move(clean);
        }

        int64_t now_epoch_seconds() noexcept
        {
            return std::chrono::duration_cast<std::chrono::seconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                .count();
        }
    }

    std::string user_library_store::make_collection_key(const std::string_view       collection_name,
                                                        const std::filesystem::path& inpx_path)
    {
        std::string_view src = trim_ws_sv(collection_name);
        if (!src.empty() && !is_legacy_unknown_collection(src))
        {
            std::string stripped = strip_trailing_date_stamps(src);
            std::string key      = book_index::normalize(stripped.empty() ? std::string{src} : stripped);
            if (!key.empty())
            {
                return key;
            }
        }

        const std::string stem     = path_to_utf8(inpx_path.stem());
        std::string       stripped = strip_trailing_date_stamps(stem);
        std::string       key      = book_index::normalize(stripped.empty() ? stem : stripped);
        return key.empty() ? std::string{"default"} : key;
    }

    std::string user_library_store::make_book_fingerprint(const book_item& book)
    {
        const std::string author = book.authors.empty() ? std::string{} : book_index::normalize(book.authors.front().full_name());
        const std::string title  = book_index::normalize(book.title);
        if (author.empty() && title.empty())
        {
            return {};
        }
        return author + "\t" + title;
    }

    std::expected<user_library_store, std::string> user_library_store::load(const std::filesystem::path& file_path)
    {
        std::error_code ec;
        if (!std::filesystem::exists(file_path, ec))
        {
            return user_library_store{};
        }

        std::ifstream in{file_path, std::ios::binary};
        if (!in)
        {
            return std::unexpected{"cannot open user library file"};
        }

        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (in.bad())
        {
            return std::unexpected{"failed reading user library file"};
        }
        if (trim_ws_sv(content).empty())
        {
            return user_library_store{};
        }

        const auto parsed = parse_json(content);
        if (!parsed)
        {
            return std::unexpected{std::format("invalid user library JSON: {}", parsed.error())};
        }
        if (!parsed->is_object())
        {
            return std::unexpected{"user library root must be a JSON object"};
        }

        user_library_store store;
        if (const auto* ver = parsed->find("version"))
        {
            if (const auto* iv = ver->as_int())
            {
                store.schema_version = static_cast<int>(*iv);
            }
        }

        if (const auto* cols = parsed->find("collections"))
        {
            const auto* cols_obj = cols->as_object();
            if (!cols_obj)
            {
                return std::unexpected{"user library 'collections' must be an object"};
            }

            for (const auto& [col_key, col_val] : *cols_obj)
            {
                const auto* arr = col_val.as_array();
                if (!arr)
                {
                    continue;
                }

                user_collection_data data;
                data.entries.reserve(arr->size());

                for (const auto& item : *arr)
                {
                    if (!item.is_object())
                    {
                        continue;
                    }

                    user_book_entry entry;
                    if (const auto* v = item.find("libid"); v && v->as_int() && *v->as_int() >= 0)
                    {
                        entry.libid = static_cast<book_item::book_id>(*v->as_int());
                    }
                    if (const auto* v = item.find("fingerprint"); v && v->as_string())
                    {
                        entry.fingerprint = *v->as_string();
                    }
                    if (const auto* v = item.find("favorite"); v && v->as_bool())
                    {
                        entry.favorite = *v->as_bool();
                    }
                    if (const auto* v = item.find("status"); v && v->as_string())
                    {
                        entry.status = parse_reading_status(*v->as_string());
                    }
                    if (const auto* v = item.find("user_rating"); v && v->as_int())
                    {
                        const int64_t r = *v->as_int();
                        entry.user_rating = (r >= 0 && r <= 5) ? static_cast<int8_t>(r) : int8_t{-1};
                    }
                    if (const auto* v = item.find("shelves"); v && v->as_array())
                    {
                        for (const auto& s : *v->as_array())
                        {
                            if (const auto* str = s.as_string())
                            {
                                entry.shelves.push_back(*str);
                            }
                        }
                        normalize_shelves(entry.shelves);
                    }
                    if (const auto* v = item.find("note"); v && v->as_string())
                    {
                        entry.note = *v->as_string();
                    }
                    if (const auto* v = item.find("updated_at"); v && v->as_int())
                    {
                        entry.updated_at = *v->as_int();
                    }

                    if (!entry.is_empty())
                    {
                        const auto existing = std::ranges::find(data.entries, entry.libid, &user_book_entry::libid);
                        if (existing != data.entries.end())
                        {
                            *existing = std::move(entry);
                        }
                        else
                        {
                            data.entries.push_back(std::move(entry));
                        }
                    }
                }

                if (!data.entries.empty())
                {
                    store.collections.emplace(col_key, std::move(data));
                }
            }
        }

        return store;
    }

    std::expected<void, std::string> user_library_store::save(const std::filesystem::path& file_path) const
    {
        std::error_code ec;
        if (file_path.has_parent_path())
        {
            std::filesystem::create_directories(file_path.parent_path(), ec);
            if (ec)
            {
                return std::unexpected{std::format("cannot create data directory: {}", ec.message())};
            }
        }

        json_value::object_t cols_obj;
        for (const auto& [col_key, col_data] : collections)
        {
            if (col_data.entries.empty())
            {
                continue;
            }
            json_value::array_t arr;
            arr.reserve(col_data.entries.size());

            for (const auto& entry : col_data.entries)
            {
                if (entry.is_empty())
                {
                    continue;
                }
                json_value::object_t obj;
                obj.emplace_back("libid", json_value{entry.libid});
                if (!entry.fingerprint.empty())
                {
                    obj.emplace_back("fingerprint", json_value{entry.fingerprint});
                }
                if (entry.favorite)
                {
                    obj.emplace_back("favorite", json_value{true});
                }
                if (entry.status != reading_status::none)
                {
                    obj.emplace_back("status", json_value{reading_status_key(entry.status)});
                }
                if (entry.user_rating >= 0)
                {
                    obj.emplace_back("user_rating", json_value{static_cast<int>(entry.user_rating)});
                }
                if (!entry.shelves.empty())
                {
                    json_value::array_t shelves_arr;
                    shelves_arr.reserve(entry.shelves.size());
                    for (const auto& s : entry.shelves)
                    {
                        shelves_arr.emplace_back(s);
                    }
                    obj.emplace_back("shelves", json_value{std::move(shelves_arr)});
                }
                if (!entry.note.empty())
                {
                    obj.emplace_back("note", json_value{entry.note});
                }
                if (entry.updated_at != 0)
                {
                    obj.emplace_back("updated_at", json_value{entry.updated_at});
                }
                arr.emplace_back(std::move(obj));
            }

            if (!arr.empty())
            {
                cols_obj.emplace_back(col_key, json_value{std::move(arr)});
            }
        }

        json_value::object_t root;
        root.emplace_back("version", json_value{current_schema_version});
        root.emplace_back("collections", json_value{std::move(cols_obj)});

        const std::string payload  = serialize_json(json_value{std::move(root)}, true);
        auto              tmp_path = file_path;
        tmp_path += ".tmp";

        {
            std::ofstream out{tmp_path, std::ios::binary | std::ios::trunc};
            if (!out)
            {
                return std::unexpected{"cannot create temporary user library file"};
            }
            out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
            out.flush();
            if (!out)
            {
                std::filesystem::remove(tmp_path, ec);
                return std::unexpected{"failed writing temporary user library file"};
            }
        }

        if (const auto moved = atomic_replace(tmp_path, file_path); !moved)
        {
            return std::unexpected{moved.error()};
        }

        return {};
    }

    std::shared_ptr<const user_library_view> user_library_store::build_view(
        const std::string_view   collection_key,
        const book_collection&   collection,
        const uint64_t           epoch,
        const std::atomic<bool>* cancel,
        std::vector<std::pair<book_item::book_id, book_item::book_id>>* remapped_libids) const
    {
        auto view   = std::make_shared<user_library_view>();
        view->epoch = epoch;

        const auto col_it = collections.find(std::string{collection_key});
        if (col_it == collections.end() || col_it->second.entries.empty())
        {
            return view;
        }

        const auto& saved = col_it->second.entries;
        view->entries.reserve(saved.size());

        ankerl::unordered_dense::map<std::string, std::vector<size_t>> unmatched_by_fp;

        for (size_t i = 0; i < saved.size(); ++i)
        {
            const auto& entry = saved[i];
            if (entry.is_empty())
            {
                continue;
            }

            if (collection.data.contains(entry.libid))
            {
                view->entries.insert_or_assign(entry.libid, entry);
            }
            else if (!entry.fingerprint.empty())
            {
                unmatched_by_fp[entry.fingerprint].push_back(i);
            }
        }

        // Single pass over collection.data ONLY when at least one entry did not match by exact libid.
        if (!unmatched_by_fp.empty())
        {
            size_t checked = 0;
            for (const auto& [id, book] : collection.data)
            {
                if (((++checked & 0x3FFu) == 0) && cancel && cancel->load(std::memory_order_relaxed))
                {
                    break;
                }
                if (view->entries.contains(id))
                {
                    continue;
                }
                const std::string fp = make_book_fingerprint(book);
                if (fp.empty())
                {
                    continue;
                }
                if (const auto fp_it = unmatched_by_fp.find(fp); fp_it != unmatched_by_fp.end() && !fp_it->second.empty())
                {
                    user_book_entry copy = saved[fp_it->second.front()];
                    if (remapped_libids && copy.libid != id)
                    {
                        remapped_libids->emplace_back(copy.libid, id);
                    }
                    copy.libid = id;
                    view->entries.insert_or_assign(id, std::move(copy));
                    fp_it->second.erase(fp_it->second.begin());
                    if (fp_it->second.empty())
                    {
                        unmatched_by_fp.erase(fp_it);
                        if (unmatched_by_fp.empty())
                        {
                            break;
                        }
                    }
                }
            }
        }

        return view;
    }

    std::shared_ptr<const user_library_view> user_library_store::build_view_fast(
        const std::string_view collection_key,
        const book_collection& collection,
        const uint64_t         epoch) const
    {
        auto view   = std::make_shared<user_library_view>();
        view->epoch = epoch;

        const auto col_it = collections.find(std::string{collection_key});
        if (col_it == collections.end())
        {
            return view;
        }

        view->entries.reserve(col_it->second.entries.size());
        for (const auto& entry : col_it->second.entries)
        {
            if (entry.is_empty())
            {
                continue;
            }
            if (collection.data.contains(entry.libid))
            {
                view->entries.insert_or_assign(entry.libid, entry);
            }
        }
        return view;
    }

    user_book_entry user_library_store::get_entry(const std::string_view collection_key, const book_item& book) const
    {
        const auto col_it = collections.find(std::string{collection_key});
        if (col_it != collections.end())
        {
            for (const auto& entry : col_it->second.entries)
            {
                if (entry.libid == book.unique_id)
                {
                    return entry;
                }
            }
        }

        user_book_entry blank;
        blank.libid       = book.unique_id;
        blank.fingerprint = make_book_fingerprint(book);
        return blank;
    }

    void user_library_store::set_entry(const std::string_view collection_key, user_book_entry entry)
    {
        normalize_shelves(entry.shelves);
        if (entry.user_rating < 0 || entry.user_rating > 5)
        {
            entry.user_rating = -1;
        }
        entry.updated_at = now_epoch_seconds();

        auto& data = collections[std::string{collection_key}];
        auto  it   = std::ranges::find(data.entries, entry.libid, &user_book_entry::libid);

        if (entry.is_empty())
        {
            if (it != data.entries.end())
            {
                data.entries.erase(it);
            }
            if (data.entries.empty())
            {
                collections.erase(std::string{collection_key});
            }
            return;
        }

        if (it != data.entries.end())
        {
            *it = std::move(entry);
        }
        else
        {
            data.entries.push_back(std::move(entry));
        }
    }

    void user_library_store::remap_entry_libids(
        const std::string_view collection_key,
        const std::span<const std::pair<book_item::book_id, book_item::book_id>> remaps)
    {
        const auto col_it = collections.find(std::string{collection_key});
        if (col_it == collections.end() || remaps.empty())
        {
            return;
        }
        auto& entries = col_it->second.entries;

        // Collect all source entries participating in this remap batch first so chained (100->200, 200->300)
        // and swapped (100<->200) IDs can be reassigned simultaneously without false collisions.
        ankerl::unordered_dense::map<book_item::book_id, size_t> index_by_id;
        index_by_id.reserve(entries.size());
        for (size_t i = 0; i < entries.size(); ++i)
        {
            index_by_id.try_emplace(entries[i].libid, i);
        }

        std::vector<std::pair<size_t, book_item::book_id>> planned;
        planned.reserve(remaps.size());
        std::unordered_set<size_t>             moving_indices;
        std::unordered_set<book_item::book_id> claimed_targets;

        for (const auto& [old_id, new_id] : remaps)
        {
            if (old_id == new_id) continue;
            const auto it = index_by_id.find(old_id);
            if (it == index_by_id.end()) continue;
            if (!moving_indices.insert(it->second).second) continue;
            planned.emplace_back(it->second, new_id);
        }

        // Apply only remaps whose target ID is not occupied by an unmoving entry or claimed twice.
        for (const auto& [idx, new_id] : planned)
        {
            if (const auto occ = index_by_id.find(new_id);
                occ != index_by_id.end() && !moving_indices.contains(occ->second))
            {
                continue;
            }
            if (!claimed_targets.insert(new_id).second)
            {
                continue;
            }
            entries[idx].libid = new_id;
        }
    }

    std::vector<std::string> user_library_store::known_shelves(const std::string_view collection_key) const
    {
        std::unordered_set<std::string> set;
        if (const auto col_it = collections.find(std::string{collection_key}); col_it != collections.end())
        {
            for (const auto& entry : col_it->second.entries)
            {
                for (const auto& s : entry.shelves)
                {
                    set.insert(s);
                }
            }
        }
        std::vector<std::string> out(set.begin(), set.end());
        std::ranges::sort(out);
        return out;
    }

}
