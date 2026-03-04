#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_loader.hpp"

class inpx_loader : public books_loader
{
    static constexpr auto STRUCTURE_INFO  = "structure.info"sv;
    static constexpr auto COLLECTION_INFO = "collection.info"sv;
    static constexpr auto VERSION_INFO    = "version.info"sv;

    static constexpr auto DEFAULT_STRUCTURE_INFO  = "AUTHOR;GENRE;TITLE;SERIES;SERNO;FILE;SIZE;LIBID;DEL;EXT;DATE;LANG;LIBRATE;KEYWORDS"sv;
    static constexpr auto DEFAULT_COLLECTION_INFO = "Unknown collection info"sv;
    static constexpr auto DEFAULT_VERSION_INFO    = "Unknown version info"sv;

    static constexpr auto INPX_FIELD_DELIMITER   = '\004';
    static constexpr auto INPX_ITEM_DELIMITER    = ':';
    static constexpr auto INPX_SUBITEM_DELIMITER = ',';

    struct thread_worker_data
    {
        const std::filesystem::path                 inpx_path;
        const std::span<std::string>                inp_namelist;
        std::expected<book_collection, std::string> result;
    };

    struct thread_worker_finalizer
    {
        explicit thread_worker_finalizer(std::expected<book_collection, std::string>& result, const std::string_view& start_message) :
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

    static bool inp_parse_authors(std::vector<book_author>& authors, const std::string_view& inp_authors)
    {
        for (auto p : inp_authors | std::views::split(INPX_ITEM_DELIMITER))
        {
            authors.emplace_back(std::string_view{p}, INPX_SUBITEM_DELIMITER);
        }

        return !authors.empty();
    }

public: //todo delete public:
    static bool inp_parse_line(book_collection& collection, const std::string_view& inp_line)
    {
        //"Стругацкий,Аркадий,Натанович:Стругацкий,Борис,Натанович:Бондаренко,Светлана,:sf:nonf_publicism:От «Отеля…» до «За миллиард лет…»17294922285231729491fb22009-11-15ru5"sv;

        book_item item;

        auto split = inp_line | std::views::split(INPX_FIELD_DELIMITER);
        auto it    = std::begin(split);

        inp_parse_authors(item.authors, std::string_view{*it});
        // item.genres


        // auto [_, ok] = collection.items.try_emplace()


        return {};
    }

    static std::expected<void, std::string> inp_parse(book_collection& collection, const std::string& inp_data)
    {
        std::string      s{inp_data};
        std::string_view q{inp_data};
        const char*      w = inp_data.c_str();
        return {};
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

        book_collection collection;

        for (const auto& inp_fn : data.inp_namelist)
        {
            auto inp_data = arc.read(inp_fn);

            if (!inp_data)
            {
                finalizer.set_error(std::format("{}: inpx read error \"{}\"", inp_fn, inp_data.error().estring));
                return;
            }

            if (auto result = inp_parse(collection, *inp_data); !result)
            {
                finalizer.set_error(std::format("{}: inp parse error \"{}\"", inp_fn, result.error()));
                return; // todo: partial inpx load in an error case
            }
        }

        data.result = std::move(collection);
    }

public:
    std::expected<book_collection, std::string> load(const std::filesystem::path& path) override
    {
        mzip::zip_file arc;

        auto res = arc.load(path);

        if (!res)
        {
            return std::unexpected{res.error().estring};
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

        const size_t                    thread_count = std::thread::hardware_concurrency();
        const std::span                 inp_files{*inp_namelist};
        std::vector<thread_worker_data> worker_data;

        worker_data.reserve(thread_count);

        const size_t chunk     = inp_namelist->size() / thread_count;
        const size_t remainder = inp_namelist->size() % thread_count;

        for (size_t offset = 0, i = 0; i < thread_count; i++)
        {
            if (const size_t size = chunk + (i < remainder ? 1 : 0))
            {
                worker_data.emplace_back(path, inp_files.subspan(offset, size));
                offset += size;
            }
            else
            {
                break;
            }
        }

        if (worker_data.empty())
        {
            return std::unexpected{"No data for thread worker"};
        }

        if (worker_data.size() == 1)
        {
            thread_worker(worker_data[0]);
        }
        else
        {
            tf::Executor executor{thread_count};
            tf::Taskflow taskflow;

            taskflow.for_each(std::begin(worker_data), std::end(worker_data), thread_worker);
            executor.run(taskflow).get();
        }

        //todo: join book collections from thread workers
        return {};
    }
};
