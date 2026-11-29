#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace litrealm
{
    // Error reported by books_loader::load() when load_progress::cancel was set by the caller.
    inline constexpr std::string_view load_cancelled = "Library load cancelled";

    struct load_progress
    {
        std::atomic<size_t> files_done{};
        std::atomic<size_t> files_total{};
        std::atomic<size_t> books{};
        // Set by the caller to abort a running load; the caller clears it before starting the next one.
        std::atomic<bool> cancel{};
    };

    struct books_loader
    {
        virtual std::expected<book_collection, std::string> load(const std::filesystem::path& path, load_progress* progress = nullptr) = 0;
        virtual                                             ~books_loader() = default;
    };
}
