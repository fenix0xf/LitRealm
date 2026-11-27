#include "pch.hpp"

#include "test_framework.hpp"
#include "test_support.hpp"

#include "inpx/inpx_loader.hpp"

namespace
{
    tests::test_adder inpx_real{"inpx.real", []
    {
        const std::filesystem::path path{std::string{tests::real_inpx_path}};

        if (!std::filesystem::exists(path))
        {
            tests::note(std::format("real inpx not found, skipping: {}", path.string()));
            return;
        }

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "real inpx must load");

        if (!collection)
        {
            tests::note(std::format("load error: {}", collection.error()));
            return;
        }

        const size_t books = collection->data.size();

        tests::note(std::format("books in DB: {}", books));
        tests::note(std::format("failed items: {}", collection->failed_items.size()));
        tests::note(std::format("source archives: {}", collection->source_archives.size()));

        tests::expect(books >= 700000, "book count sanity check (>= 700000)");
        tests::expect(collection->failed_items.size() >= 6, "at least 6 failed items (empty titles)");
        tests::expect(collection->inpx_path == path, "inpx path is stored");
        tests::expect(!collection->collection_name.empty(), "collection name is stored");
        tests::expect(!collection->version.empty(), "collection version is stored");
        tests::expect(!collection->source_archives.empty(), "source archives are stored");

        size_t invalid_sources = 0;

        for (const auto& [id, book] : collection->data)
        {
            if (book.source >= collection->source_archives.size())
            {
                ++invalid_sources;
            }
        }

        tests::expect(invalid_sources == 0, "every book has a valid source archive index");

        const std::string_view query            = "Стругацкий";
        const std::string      normalized_query = litrealm::book_index::normalize(query);

        size_t      expected_active  = 0;
        size_t      expected_deleted = 0;
        std::string buffer;

        for (const auto& entry : collection->data)
        {
            if (!entry.second.rindex_text(buffer) || litrealm::book_index::normalize(buffer).find(normalized_query) == std::string::npos)
            {
                continue;
            }

            if (entry.second.is_deleted)
            {
                ++expected_deleted;
            }
            else
            {
                ++expected_active;
            }
        }

        const auto found_default = collection->search(query);
        const auto found_active  = collection->search(query, {.filter = litrealm::books_filter::active});
        const auto found_all     = collection->search(query, {.filter = litrealm::books_filter::all});
        const auto found_deleted = collection->search(query, {.filter = litrealm::books_filter::deleted});

        tests::note(std::format("normalized matches: active {}, deleted {}, all {}",
                                expected_active,
                                expected_deleted,
                                expected_active + expected_deleted));
        tests::note(std::format("search results: default {}, active {}, all {}, deleted {}",
                                found_default.size(),
                                found_active.size(),
                                found_all.size(),
                                found_deleted.size()));

        tests::expect(found_default.size() == expected_active, "default search returns exactly the active matching books");
        tests::expect(found_active.size() == expected_active, "active search returns exactly the matching books");
        tests::expect(found_all.size() == expected_active + expected_deleted, "all search returns exactly the matching books");
        tests::expect(found_deleted.size() == expected_deleted, "deleted search returns exactly the deleted matching books");

        const std::string_view multi_query      = "Пушкин Онегин";
        const auto             multi            = collection->search(multi_query, {.filter = litrealm::books_filter::all});
        const std::string      multi_normalized = litrealm::book_index::normalize(multi_query);
        const auto             multi_tokens     = litrealm::detail::split_whitespace(multi_normalized);

        size_t expected_multi = 0;

        for (const auto& entry : collection->data)
        {
            if (!entry.second.rindex_text(buffer))
            {
                continue;
            }

            const std::string normalized_text = litrealm::book_index::normalize(buffer);

            if (std::ranges::all_of(multi_tokens, [&](auto token) { return normalized_text.find(token) != std::string::npos; }))
            {
                ++expected_multi;
            }
        }

        tests::note(std::format("multi-token matches: expected {}, search {}", expected_multi, multi.size()));
        tests::expect(!multi.empty(), "multi-token query must find books");
        tests::expect(multi.size() == expected_multi, "multi-token search returns exactly the matching books");
    }};
}
