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
        miniz_cpp::zip_file arc(path);

        std::string structure_info{DEFAULT_STRUCTURE_INFO};
        std::string collection_info{DEFAULT_COLLECTION_INFO};
        std::string version_info{DEFAULT_VERSION_INFO};

        if (auto structure = arc.read(STRUCTURE_INFO))
        {
            structure_info = *structure;
            std::println("Can not read {}: {}. Default structure will be used.", STRUCTURE_INFO, structure.error());
        }

        if (auto collection = arc.read(COLLECTION_INFO))
        {
            collection_info = *collection;
        }
        else
        {
            std::println("Can not read {}: {}", COLLECTION_INFO, collection.error());
        }

        if (auto version = arc.read(VERSION_INFO))
        {
            version_info = *version;
        }
        else
        {
            std::println("Can not read {}: {}", VERSION_INFO, version.error());
        }

        auto arc_files = arc.namelist();


        book_collection collection;

        collection.items.reserve(10000);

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
