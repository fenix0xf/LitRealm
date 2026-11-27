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
        const auto             found            = collection->search(query);

        size_t      expected = 0;
        std::string buffer;

        for (const auto& entry : collection->data)
        {
            if (entry.second.rindex_text(buffer) && litrealm::book_index::normalize(buffer).find(normalized_query) != std::string::npos)
            {
                ++expected;
            }
        }

        tests::note(std::format("normalized substring matches: {}, search results: {}", expected, found.size()));
        tests::expect(found.size() == expected, "search returns exactly the matching books (no false positives/negatives)");
    }};
}
