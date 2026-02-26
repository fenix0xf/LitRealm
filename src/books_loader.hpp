#pragma once

#include "pch.hpp"

#include "books_common.hpp"

struct books_loader
{
    virtual std::expected<book_collection, std::string> load(const std::filesystem::path& path) = 0;
};
