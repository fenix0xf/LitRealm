#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace litrealm
{
    struct load_progress
    {
        std::atomic<size_t> files_done{};
        std::atomic<size_t> files_total{};
        std::atomic<size_t> books{};
    };

    struct books_loader
    {
        virtual std::expected<book_collection, std::string> load(const std::filesystem::path& path, load_progress* progress = nullptr) = 0;
        virtual                                             ~books_loader() = default;
    };
}
