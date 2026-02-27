#pragma once

#include "pch.hpp"

#include "books_loader.hpp"

struct inpx_loader : books_loader
{
    static constexpr auto STRUCTURE_INFO  = "structure.info"sv;
    static constexpr auto COLLECTION_INFO = "collection.info"sv;
    static constexpr auto VERSION_INFO    = "version.info"sv;

    static constexpr auto DEFAULT_STRUCTURE_INFO  = "AUTHOR;GENRE;TITLE;SERIES;SERNO;FILE;SIZE;LIBID;DEL;EXT;DATE;LANG;LIBRATE;KEYWORDS"sv;
    static constexpr auto DEFAULT_COLLECTION_INFO = "Unknown collection info"sv;
    static constexpr auto DEFAULT_VERSION_INFO    = "Unknown version info"sv;

    static constexpr char INPX_FIELD_DELIMITER   = '\x04';
    static constexpr char INPX_ITEM_DELIMITER    = ':';
    static constexpr char INPX_SUBITEM_DELIMITER = ',';

    std::expected<book_collection, std::string> load(const std::filesystem::path& path) override
    {
        mzip::zip_file arc;

        auto res = arc.load(path);

        if (!res)
        {
            return std::unexpected{res.error().zip_error_string};
        }

        std::string structure_info{DEFAULT_STRUCTURE_INFO};
        std::string collection_info{DEFAULT_COLLECTION_INFO};
        std::string version_info{DEFAULT_VERSION_INFO};

        if (auto structure = arc.read(STRUCTURE_INFO))
        {
            structure_info = *structure;
            std::println("Can not read {}: {}. Default structure will be used.", STRUCTURE_INFO, structure.error().zip_error_string);
        }

        if (auto collection = arc.read(COLLECTION_INFO))
        {
            collection_info = *collection;
        }
        else
        {
            std::println("Can not read {}: {}", COLLECTION_INFO, collection.error().zip_error_string);
        }

        if (auto version = arc.read(VERSION_INFO))
        {
            version_info = *version;
        }
        else
        {
            std::println("Can not read {}: {}", VERSION_INFO, version.error().zip_error_string);
        }

        auto inp_namelist = arc.namelist(".inp"sv);

        if (!inp_namelist)
        {
            return std::unexpected{inp_namelist.error().zip_error_string};
        }

        if (inp_namelist->empty())
        {
            return std::unexpected{"Can not find inp files in inpx archive"};
        }

        const auto& inp_files = *inp_namelist;

        auto inp_data = arc.read(inp_files[0]);

        if (!inp_data)
        {
            return std::unexpected{inp_data.error().zip_error_string};
        }

        //todo parse inp files

        book_collection collection;

        collection.items.reserve(5000);

        book_item book{};

        for (book_id i = 0; i < 10000000; i++)
        {
            auto [_, ok] = collection.items.emplace(i, book);

            if (!ok)
            {
                break;
            }
        }

        return collection;
    }
};
