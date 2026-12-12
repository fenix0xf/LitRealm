#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace litrealm
{
    [[nodiscard]] std::filesystem::path index_cache_path(const std::filesystem::path& inpx_path,
                                                         const std::filesystem::path& cache_dir);

    std::expected<book_collection, std::string> load_index_cache(const std::filesystem::path& inpx_path,
                                                                 const std::filesystem::path& cache_path,
                                                                 const std::atomic<bool>*     cancel = nullptr);

    std::expected<void, std::string> save_index_cache(const book_collection&       collection,
                                                      const std::filesystem::path& cache_path,
                                                      const std::atomic<bool>*     cancel = nullptr);
}
