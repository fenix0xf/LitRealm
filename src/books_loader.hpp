#pragma once

#include "pch.hpp"

#include "books_common.hpp"

struct books_loader
{
    enum class error: uint32_t { success, failure }; // todo

    virtual std::expected<book_collection, error> load(const std::filesystem::path& path) = 0;
};
