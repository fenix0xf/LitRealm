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
        static constexpr auto DEFAULT_COLLECTION_INFO = "Unknown collection info"sv;
        static constexpr auto DEFAULT_VERSION_INFO    = "Unknown version info"sv;

        static constexpr auto INPX_FIELD_DELIMITER   = '\004';
        static constexpr auto INPX_ITEM_DELIMITER    = ':';
        static constexpr auto INPX_SUBITEM_DELIMITER = ',';

        struct thread_worker_data
        {
            const std::string                           worker_name;
            const std::filesystem::path                 inpx_path;
            const std::span<std::string>                inp_namelist;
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

        static std::expected<void, std::string> inp_parse_line(book_collection& collection, std::string_view inp_line)
        {
            book_item item;

            auto split = inp_line | std::views::split(INPX_FIELD_DELIMITER);
            auto it    = std::begin(split);

            // AUTHOR;
            if (auto authors = std::string_view{*it}; !inp_parse_authors(item.authors, authors))
            {
                return std::unexpected{std::format("Parse error, AUTHOR: \"{}\"", authors)};
            }

            // GENRE;
            if (auto genres = std::string_view{*++it}; !inp_parse_items(item.genres, genres))
            {
                // no error
            }

            // TITLE;
            item.title = std::string_view{*++it};

            if (item.title.empty())
            {
                return std::unexpected{std::format("Parse error, TITLE: \"{}\"", item.title)};
            }

            // SERIES; SERNO;
            {
                const std::string_view name{*++it};
                const std::string_view num_in_series{*++it};
                item.series = book_series{name, num_in_series};
            }

            // FILE; SIZE; LIBID; DEL; EXT;
            {
                const std::string_view name{*++it}; // FILE; filename w/o extension
                const std::string_view size{*++it};

                const std::string_view id{*++it};

                if (std::from_chars(id.data(), id.data() + id.size(), item.unique_id).ec != std::errc{})
                {
                    return std::unexpected{std::format("Parse error, LIBID: \"{}\"", id)};
                }

                const std::string_view is_deleted{*++it}; // DEL; zero or empty - the book is present, 1 - the book is deleted.
                const std::string_view ext{*++it};        // EXT; extension without the front dot.

                item.file       = book_file{name, ext, size};
                item.is_deleted = is_deleted.size() == 1 && is_deleted[0] == '1';
            }

            // DATE;
            item.date = book_date{std::string_view{*++it}};

            // LANG;
            item.lang = std::string_view{*++it};

            // LIBRATE;
            {
                const std::string_view rate{*++it};
                uint32_t               u32rate;

                item.rate = std::from_chars(rate.data(), rate.data() + rate.size(), u32rate).ec == std::errc{}
                                ? static_cast<int32_t>(u32rate)
                                : -1;
            }

            // KEYWORDS;
            if (auto keywords = std::string_view{*++it}; !inp_parse_items(item.keywords, keywords))
            {
                // no error
            }

            if (const auto result = collection.emplace(std::move(item)); !result)
            {
                return std::unexpected{result.error()};
            }

            return {}; // no error
        }

        static void inp_parse(book_collection& collection, std::string_view inp_data, const std::string& inp_name)
        {
            for (auto line : inp_split_lines(inp_data))
            {
                if (line.empty()) [[unlikely]]
                {
                    continue;
                }

                if (const auto result = inp_parse_line(collection, line); !result) [[unlikely]]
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

            for (const auto& inp_name : data.inp_namelist)
            {
                auto inp_data = arc.read(inp_name);

                if (!inp_data)
                {
                    finalizer.set_error(std::format("{}: inpx read error \"{}\"", inp_name, inp_data.error().estring));
                    return;
                }

                inp_parse(collection, *inp_data, inp_name);
            }

            data.result = std::move(collection);
        }

        static std::expected<book_collection, std::string> join_results(std::vector<thread_worker_data>& workers)
        {
            book_collection* collection{};
            size_t           max_size{};

            for (auto& worker : workers)
            {
                if (!worker.result)
                {
                    std::println("{}: load error \"{}\"", worker.worker_name, worker.result.error());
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
                return std::unexpected{std::string{"All thread workers failed to load"}};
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
        std::expected<book_collection, std::string> load(const std::filesystem::path& path) override
        {
            mzip::zip_file arc;

            if (auto result = arc.load(path); !result)
            {
                return std::unexpected{result.error().estring};
            }

            std::string structure_info{DEFAULT_STRUCTURE_INFO};
            std::string collection_info{DEFAULT_COLLECTION_INFO};
            std::string version_info{DEFAULT_VERSION_INFO};

            if (auto structure = arc.read(STRUCTURE_INFO))
            {
                structure_info = *structure;
                std::println("Can not read {}: {}. Default structure will be used.", STRUCTURE_INFO, structure.error().estring);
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
                return std::unexpected{inp_namelist.error().estring};
            }

            if (inp_namelist->empty())
            {
                return std::unexpected{"Can not find inp files in inpx archive"};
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
                    workers.emplace_back(std::format("Thread {}, files {}", i, size), path, inp_files.subspan(offset, size));
                    offset += size;
                }
                else
                {
                    break;
                }
            }

            if (workers.empty())
            {
                return std::unexpected{"No data for thread workers"};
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

            return join_results(workers);
        }
    };
}
