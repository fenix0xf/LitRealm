#pragma once

#include "pch.hpp"

#include "books_loader.hpp"

struct inpx_loader : books_loader
{
    std::expected<book_collection, error> load(const std::filesystem::path& path) override
    {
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
