#pragma once

#include "pch.hpp"

#include "books_loader.hpp"

struct inpx_loader : books_loader
{
    std::expected<book_collection, error> load(const std::filesystem::path& path) override
    {
        book_collection books;

        return books;
    }
};