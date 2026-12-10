#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_loader.hpp"

namespace litrealm
{
    class inpx_loader final : public books_loader
    {
        static constexpr auto STRUCTURE_INFO  = "structure.info"sv;
        static constexpr auto COLLECTION_INFO = "collection.info"sv;
        static constexpr auto VERSION_INFO    = "version.info"sv;

        static constexpr auto DEFAULT_STRUCTURE_INFO =
            "AUTHOR;GENRE;TITLE;SERIES;SERNO;FILE;SIZE;LIBID;DEL;EXT;DATE;LANG;LIBRATE;KEYWORDS"sv;

        static constexpr auto INPX_FIELD_DELIMITER     = '\004';
        static constexpr auto INPX_ITEM_DELIMITER      = ':';
        static constexpr auto INPX_SUBITEM_DELIMITER   = ',';
        static constexpr auto INPX_STRUCTURE_DELIMITER = ';';

        static std::string trim(std::string_view text)
        {
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
            {
                text.remove_prefix(1);
            }

            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
            {
                text.remove_suffix(1);
            }

            return std::string{text};
        }

        static std::string first_line(std::string_view text)
        {
            if (text.starts_with("\xEF\xBB\xBF"sv))
            {
                text.remove_prefix(3); // UTF-8 BOM in collection.info
            }

            if (const auto pos = text.find('\n'); pos != std::string_view::npos)
            {
                text = text.substr(0, pos);
            }

            return trim(text);
        }

        enum class inpx_field
        {
            ignore,
            author,
            genre,
            title,
            series,
            serno,
            file,
            size,
            libid,
            del,
            ext,
            date,
            lang,
            librate,
            keywords,
        };

        static inpx_field parse_field(std::string_view token)
        {
            while (!token.empty() && std::isspace(static_cast<unsigned char>(token.front())))
            {
                token.remove_prefix(1);
            }

            while (!token.empty() && std::isspace(static_cast<unsigned char>(token.back())))
            {
                token.remove_suffix(1);
            }

            std::string upper;
            upper.reserve(token.size());

            for (unsigned char c : token)
            {
                upper.push_back(static_cast<char>(std::toupper(c)));
            }

            if (upper == "AUTHOR") return inpx_field::author;
            if (upper == "GENRE") return inpx_field::genre;
            if (upper == "TITLE") return inpx_field::title;
            if (upper == "SERIES") return inpx_field::series;
            if (upper == "SERNO") return inpx_field::serno;
            if (upper == "FILE") return inpx_field::file;
            if (upper == "SIZE") return inpx_field::size;
            if (upper == "LIBID") return inpx_field::libid;
            if (upper == "DEL") return inpx_field::del;
            if (upper == "EXT") return inpx_field::ext;
            if (upper == "DATE") return inpx_field::date;
            if (upper == "LANG") return inpx_field::lang;
            if (upper == "LIBRATE") return inpx_field::librate;
            if (upper == "KEYWORDS") return inpx_field::keywords;

            return inpx_field::ignore;
        }

        static std::vector<inpx_field> parse_structure(std::string_view structure)
        {
            std::vector<inpx_field> fields;

            for (auto token : structure | std::views::split(INPX_STRUCTURE_DELIMITER))
            {
                fields.push_back(parse_field(std::string_view{token}));
            }

            return fields;
        }

        struct thread_worker_data
        {
            const std::string                  worker_name;
            const std::filesystem::path        inpx_path;
            const uint32_t                     source_base;
            const std::span<std::string>       inp_namelist;
            const std::span<const inpx_field>  structure;
            load_progress*                     progress;
            std::expected<book_collection, std::string> result;
        };

        struct thread_worker_finalizer
        {
            explicit thread_worker_finalizer(std::expected<book_collection, std::string>& result, std::string_view start_message) :
                m_result{result}
            {
                std::println("Start thread_worker TID: {}, {}", std::this_thread::get_id(), start_message);
            }

            ~thread_worker_finalizer()
            {
                if (!m_result)
                {
                    std::println("Stop thread_worker TID: {}, error: {}", std::this_thread::get_id(), m_result.error());
                }
                else
                {
                    std::println("Stop thread_worker TID: {}", std::this_thread::get_id());
                }
            }

            void set_error(const std::string& error) const
            {
                m_result = std::unexpected{error};
            }

        private:
            std::expected<book_collection, std::string>& m_result;
        };

        static bool inp_parse_authors(std::vector<book_author>& authors, std::string_view inp_authors)
        {
            for (auto p : inp_authors | std::views::split(INPX_ITEM_DELIMITER))
            {
                if (!p.empty())
                {
                    authors.emplace_back(std::string_view{p}, INPX_SUBITEM_DELIMITER);
                }
            }

            return !authors.empty();
        }

        static bool inp_parse_items(std::vector<std::string>& items, std::string_view inp_items)
        {
            for (auto p : inp_items | std::views::split(INPX_ITEM_DELIMITER))
            {
                if (!p.empty())
                {
                    items.emplace_back(std::string_view{p});
                }
            }

            return !items.empty();
        }

        static auto inp_split_lines(std::string_view inp_data)
        {
            return inp_data | std::views::split('\n') | std::views::transform([](auto&& line) -> std::string_view
            {
                std::string_view sv(line);

                if (!sv.empty() && sv.back() == '\r')
                {
                    sv.remove_suffix(1);
                }

                return sv;
            });
        }

        static std::expected<void, std::string> inp_parse_line(book_collection&                    collection,
                                                              const std::span<const inpx_field> fields,
                                                              const uint32_t                    source,
                                                              std::string_view                  inp_line)
        {
            book_item item;
            item.source = source;

            std::string_view series_name{};
            std::string_view series_num{};
            std::string_view file_name{};
            std::string_view file_ext{};
            std::string_view file_size{};

            bool libid_seen{};
            bool libid_valid{};

            size_t column_index{};

            for (auto column : inp_line | std::views::split(INPX_FIELD_DELIMITER))
            {
                if (column_index >= fields.size())
                {
                    break; // extra columns beyond the declared structure are ignored
                }

                const std::string_view value{column};

                switch (fields[column_index])
                {
                case inpx_field::author:
                    inp_parse_authors(item.authors, value);
                    break;
                case inpx_field::genre:
                    inp_parse_items(item.genres, value);
                    break;
                case inpx_field::title:
                    item.title = std::string{value};
                    break;
                case inpx_field::series:
                    series_name = value;
                    break;
                case inpx_field::serno:
                    series_num = value;
                    break;
                case inpx_field::file:
                    file_name = value;
                    break;
                case inpx_field::size:
                    file_size = value;
                    break;
                case inpx_field::libid:
                    libid_seen  = true;
                    libid_valid = detail::parse_u32(value, item.unique_id);
                    break;
                case inpx_field::del:
                    item.is_deleted = value.size() == 1 && value[0] == '1';
                    break;
                case inpx_field::ext:
                    file_ext = value;
                    break;
                case inpx_field::date:
                    item.date = book_date{value};
                    break;
                case inpx_field::lang:
                    item.lang = std::string{value};
                    break;
                case inpx_field::librate:
                {
                    uint32_t rate{};

                    item.rate = detail::parse_u32(value, rate) && rate <= 5 ? static_cast<int32_t>(rate) : -1;
                    break;
                }
                case inpx_field::keywords:
                    inp_parse_items(item.keywords, value);
                    break;
                case inpx_field::ignore:
                    break;
                }

                column_index++;
            }

            if (item.authors.empty())
            {
                return std::unexpected{"Parse error, AUTHOR: empty or missing"};
            }

            if (item.title.empty())
            {
                return std::unexpected{"Parse error, TITLE: empty or missing"};
            }

            if (!libid_seen || !libid_valid)
            {
                return std::unexpected{"Parse error, LIBID: empty or invalid"};
            }

            item.series = book_series{series_name, series_num};
            item.file   = book_file{file_name, file_ext, file_size};

            if (const auto result = collection.emplace(std::move(item)); !result)
            {
                return std::unexpected{result.error()};
            }

            return {}; // no error
        }

        static void inp_parse(book_collection&                    collection,
                              const std::span<const inpx_field> fields,
                              const uint32_t                    source,
                              std::string_view                  inp_data,
                              const std::string&                inp_name)
        {
            for (auto line : inp_split_lines(inp_data))
            {
                if (line.empty()) [[unlikely]]
                {
                    continue;
                }

                if (const auto result = inp_parse_line(collection, fields, source, line); !result) [[unlikely]]
                {
                    collection.failed_items.emplace_back(std::format("{}; {} line: {}", result.error(), inp_name, line));
                }
            }
        }

        static void thread_worker(thread_worker_data& data)
        {
            thread_worker_finalizer finalizer{data.result, std::format("inp_namelist: {}", data.inp_namelist)};

            mzip::zip_file arc;

            if (auto result = arc.load(data.inpx_path); !result)
            {
                finalizer.set_error(std::format("{}: inpx load error \"{}\"", data.inpx_path.string(), result.error().estring));
                return;
            }

            book_collection collection{};

            for (size_t i = 0; i < data.inp_namelist.size(); ++i)
            {
                // Checked between inp files, so the load stops at the next file boundary instead of
                // parsing the whole archive. Cancellation is not reported by the worker; load() turns
                // it into a distinct result.
                if (data.progress && data.progress->cancel.load(std::memory_order_relaxed))
                {
                    return;
                }

                const auto& inp_name = data.inp_namelist[i];
                auto        inp_data = arc.read(inp_name);

                if (!inp_data)
                {
                    finalizer.set_error(std::format("{}: inpx read error \"{}\"", inp_name, inp_data.error().estring));
                    return;
                }

                const size_t books_before = collection.data.size();

                inp_parse(collection,
                          data.structure,
                          data.source_base + static_cast<uint32_t>(i),
                          *inp_data,
                          inp_name);

                if (data.progress)
                {
                    data.progress->books.fetch_add(collection.data.size() - books_before, std::memory_order_relaxed);
                    data.progress->files_done.fetch_add(1, std::memory_order_relaxed);
                }
            }

            data.result = std::move(collection);
        }

        static std::expected<book_collection, std::string> join_results(std::vector<thread_worker_data>& workers)
        {
            book_collection* collection{};
            size_t           max_size{};
            std::vector<std::string> worker_errors;

            for (auto& worker : workers)
            {
                if (!worker.result)
                {
                    std::println("{}: load error \"{}\"", worker.worker_name, worker.result.error());
                    worker_errors.emplace_back(std::format("{}: {}", worker.worker_name, worker.result.error()));
                    continue;
                }

                if (!collection || worker.result->data.size() > max_size)
                {
                    collection = &*worker.result;
                    max_size   = worker.result->data.size();
                }
            }

            if (!collection)
            {
                return std::unexpected{to_utf8(_("All thread workers failed to load"))};
            }

            std::vector<book_item::book_id> duplicates;

            for (auto& worker : workers)
            {
                if (!worker.result || &*worker.result == collection)
                {
                    continue;
                }

                for (auto& [id, item] : worker.result->data)
                {
                    if (auto [_, inserted] = collection->data.try_emplace(id, std::move(item)); !inserted)
                    {
                        duplicates.push_back(id);
                        collection->failed_items.emplace_back(std::format("Non unique book id: \"{}\"; {}", id, item));
                    }
                }

                collection->index.append(worker.result->index);
                collection->failed_items.append_range(worker.result->failed_items);
            }

            // A failed worker leaves a partial library; keep its reason next to the per-line failures so
            // the caller can report that the load is incomplete.
            collection->failed_items.append_range(worker_errors);

            if (!duplicates.empty())
            {
                // The duplicated ids were indexed by several workers; drop their postings, then re-index
                // the single stored book so the search index matches the merged data exactly.
                std::ranges::sort(duplicates);
                duplicates.erase(std::unique(duplicates.begin(), duplicates.end()), duplicates.end());

                collection->index.remove_ids(duplicates);

                for (auto id : duplicates)
                {
                    if (auto it = collection->data.find(id); it != collection->data.end())
                    {
                        collection->index.add(it->second);
                    }
                }
            }

            return std::expected<book_collection, std::string>{std::move(*collection)};
        }

    public:
        std::expected<book_collection, std::string> load(const std::filesystem::path& path, load_progress* progress = nullptr) override
        {
            mzip::zip_file arc;

            if (auto result = arc.load(path); !result)
            {
                return std::unexpected{to_utf8(wxString::Format(_("Can not read the INPX archive: %s"),
                                                                wxString::FromUTF8(result.error().estring)))};
            }

            std::string structure_info{DEFAULT_STRUCTURE_INFO};
            std::string collection_info = to_utf8(_("Unknown collection info"));
            std::string version_info    = to_utf8(_("Unknown version info"));

            if (auto structure = arc.read(STRUCTURE_INFO))
            {
                structure_info = *structure;
            }
            else
            {
                std::println("Can not read {}: {}. Default structure will be used.", STRUCTURE_INFO, structure.error().estring);
            }

            std::vector<inpx_field> structure_fields = parse_structure(structure_info);

            // An empty structure.info, or one without the AUTHOR column, parses no book at all; fall back
            // to the default structure instead of loading an empty library.
            if (std::ranges::find(structure_fields, inpx_field::author) == structure_fields.end())
            {
                std::println("{} has no AUTHOR column; the default structure will be used.", STRUCTURE_INFO);
                structure_info   = DEFAULT_STRUCTURE_INFO;
                structure_fields = parse_structure(structure_info);
            }

            if (auto collection = arc.read(COLLECTION_INFO))
            {
                collection_info = *collection;
            }
            else
            {
                std::println("Can not read {}: {}", COLLECTION_INFO, collection.error().estring);
            }

            if (auto version = arc.read(VERSION_INFO))
            {
                version_info = *version;
            }
            else
            {
                std::println("Can not read {}: {}", VERSION_INFO, version.error().estring);
            }

            auto inp_namelist = arc.namelist(".inp"sv);

            if (!inp_namelist)
            {
                return std::unexpected{to_utf8(wxString::Format(_("Can not list the INPX archive contents: %s"),
                                                                wxString::FromUTF8(inp_namelist.error().estring)))};
            }

            if (inp_namelist->empty())
            {
                return std::unexpected{to_utf8(_("Can not find inp files in inpx archive"))};
            }

            if (progress)
            {
                progress->files_done.store(0, std::memory_order_relaxed);
                progress->books.store(0, std::memory_order_relaxed);
                progress->files_total.store(inp_namelist->size(), std::memory_order_relaxed);
            }

            const auto is_cancelled = [progress]
            {
                return progress && progress->cancel.load(std::memory_order_relaxed);
            };

            if (is_cancelled())
            {
                return std::unexpected{std::string{load_cancelled}};
            }

            const size_t                    thread_count = std::max<size_t>(1, std::thread::hardware_concurrency());
            const std::span                 inp_files{*inp_namelist};
            std::vector<thread_worker_data> workers;

            workers.reserve(thread_count);

            const size_t chunk     = inp_namelist->size() / thread_count;
            const size_t remainder = inp_namelist->size() % thread_count;

            for (size_t offset = 0, i = 0; i < thread_count; i++)
            {
                if (const size_t size = chunk + (i < remainder ? 1 : 0))
                {
                    workers.emplace_back(std::format("Thread {}, files {}", i, size),
                                         path,
                                         static_cast<uint32_t>(offset),
                                         inp_files.subspan(offset, size),
                                         std::span<const inpx_field>{structure_fields},
                                         progress);
                    offset += size;
                }
                else
                {
                    break;
                }
            }

            if (workers.empty())
            {
                return std::unexpected{to_utf8(_("No data for thread workers"))};
            }

            if (workers.size() == 1)
            {
                thread_worker(workers[0]);
            }
            else
            {
                tf::Executor executor{thread_count};
                tf::Taskflow taskflow;

                taskflow.for_each(std::begin(workers), std::end(workers), thread_worker);
                executor.run(taskflow).get();
            }

            if (is_cancelled())
            {
                return std::unexpected{std::string{load_cancelled}};
            }

            auto loaded = join_results(workers);

            // Checked again: a worker that was cancelled returns an empty collection, which would
            // otherwise be merged into a partially loaded result.
            if (is_cancelled())
            {
                return std::unexpected{std::string{load_cancelled}};
            }

            if (!loaded)
            {
                return loaded;
            }

            loaded->inpx_path       = path;
            loaded->collection_name = first_line(collection_info);
            loaded->version         = trim(version_info);

            loaded->source_archives.reserve(inp_namelist->size());

            for (const auto& inp_name : *inp_namelist)
            {
                loaded->source_archives.emplace_back(std::filesystem::path{inp_name}.replace_extension(".zip"));
            }

            return loaded;
        }
    };
}
