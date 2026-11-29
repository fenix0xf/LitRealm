#include "pch.hpp"

#include "test_framework.hpp"
#include "test_support.hpp"

#include "inpx/inpx_loader.hpp"
#include "books_cover.hpp"
#include "books_export.hpp"

namespace
{
    bool looks_like_image(const std::vector<std::byte>& data)
    {
        static constexpr std::array<unsigned char, 8> png{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

        if (data.size() >= png.size() && std::memcmp(data.data(), png.data(), png.size()) == 0)
        {
            return true;
        }

        if (data.size() >= 3 && static_cast<unsigned char>(data[0]) == 0xFF && static_cast<unsigned char>(data[1]) == 0xD8
            && static_cast<unsigned char>(data[2]) == 0xFF)
        {
            return true;
        }

        if (data.size() >= 6)
        {
            const std::string_view head{reinterpret_cast<const char*>(data.data()), 6};

            if (head.starts_with("GIF87a") || head.starts_with("GIF89a"))
            {
                return true;
            }
        }

        return false;
    }

    void check_real_cover(const litrealm::book_collection& collection, uint32_t id, std::string_view label)
    {
        const auto it = collection.data.find(id);

        if (it == collection.data.end())
        {
            tests::note(std::format("cover test book {} not found", id));
            return;
        }

        const auto started = std::chrono::steady_clock::now();
        const auto cover   = litrealm::extract_cover(collection, it->second);
        const auto elapsed =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();

        tests::note(std::format("{} cover took {:.1f} ms", label, elapsed));
        tests::expect(cover.has_value(), std::format("{} cover extraction must succeed", label));

        if (cover)
        {
            tests::note(std::format("{} cover bytes: {}", label, cover->size()));
            tests::expect(!cover->empty(), std::format("{} cover must not be empty", label));
            tests::expect(looks_like_image(*cover), std::format("{} cover must look like an image", label));
        }
    }

    tests::test_adder inpx_real{"inpx.real", []
    {
        const auto path = tests::real_inpx_path();

        if (path.empty())
        {
            tests::skip("LITREALM_REAL_INPX is not set");
            return;
        }

        if (!std::filesystem::exists(path))
        {
            tests::skip(std::format("real inpx not found: {}", path.string()));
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

        tests::expect(books >= 710000, "book count stays close to the bundled collection (710567 books)");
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
        const auto             multi_tokens     = litrealm::book_index::search_tokens(multi_normalized);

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

        const auto target_it = collection->data.find(170246);
        tests::expect(target_it != collection->data.end(), "book 170246 is available for the search regression");

        if (target_it != collection->data.end())
        {
            for (auto query : {"звезды холодные игрушки", "Звёзды — холодные игрушки", "Лукьяненко С.", "звезды-холодные"})
            {
                const auto found = collection->search(query, {.filter = litrealm::books_filter::all});
                const bool has   = std::ranges::any_of(found, [](const auto& book) { return book.get().unique_id == 170246; });

                tests::note(std::format("search regression \"{}\": {} results, target={}", query, found.size(), has));
                tests::expect(has, std::format("query \"{}\" must find book 170246", query));
            }
        }

        const auto export_it = collection->data.find(24);

        tests::expect(export_it != collection->data.end(), "book 24 is available for the real export test");

        if (export_it != collection->data.end())
        {
            const auto output_dir = std::filesystem::temp_directory_path() / "litrealm_tests" / "real_export";

            std::filesystem::remove_all(output_dir);
            std::filesystem::create_directories(output_dir);

            const auto export_started = std::chrono::steady_clock::now();
            const auto exported       = litrealm::export_book(*collection, export_it->second, output_dir);
            const auto export_ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - export_started).count();

            tests::note(std::format("real export took {:.1f} ms", export_ms));
            tests::expect(exported.has_value(), "real book export must succeed");

            if (exported)
            {
                tests::note("real book exported from its source archive");

                std::error_code ec;
                const auto      size = std::filesystem::file_size(*exported, ec);

                tests::expect(!ec, "exported file must be readable");
                tests::expect(size == export_it->second.file.size, "exported size matches the INPX size");

                std::ifstream stream{*exported, std::ios::binary};
                std::array<char, 512> head{};
                stream.read(head.data(), static_cast<std::streamsize>(head.size()));

                const std::string_view head_view{head.data(), static_cast<size_t>(stream.gcount())};

                tests::expect(head_view.find("FictionBook") != std::string_view::npos, "exported file looks like FB2");
            }

            std::filesystem::remove_all(output_dir);
        }

        check_real_cover(*collection, 458367, "cp1251");
        check_real_cover(*collection, 457094, "utf8");
    }};

    tests::test_adder inpx_real_cancel{"inpx.real.cancel", []
    {
        const auto path = tests::real_inpx_path();

        if (path.empty())
        {
            tests::skip("LITREALM_REAL_INPX is not set");
            return;
        }

        if (!std::filesystem::exists(path))
        {
            tests::skip(std::format("real inpx not found: {}", path.string()));
            return;
        }

        litrealm::load_progress progress;
        std::atomic<bool>     saw_progress{};

        // Cancel from another thread once the first inp file has been read, so the check runs during the load.
        std::jthread watcher{[&progress, &saw_progress]
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};

            while (progress.files_done.load(std::memory_order_relaxed) == 0 && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }

            saw_progress.store(progress.files_done.load(std::memory_order_relaxed) > 0, std::memory_order_relaxed);
            progress.cancel.store(true, std::memory_order_relaxed);
        }};

        litrealm::inpx_loader loader;
        const auto            started    = std::chrono::steady_clock::now();
        auto                  collection = loader.load(path, &progress);
        const double          elapsed_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();

        watcher.join();

        tests::note(std::format("cancelled load took {:.1f} ms", elapsed_ms));
        tests::note(std::format("files done: {} of {}", progress.files_done.load(), progress.files_total.load()));

        tests::expect(!collection.has_value(), "a load cancelled during parsing must fail");
        tests::expect(!collection && collection.error() == litrealm::load_cancelled, "the load reports cancellation");
        // The real library has hundreds of inp files and takes seconds, so cancellation always lands
        // on the first ones; a full parse here, or none at all, would mean the worker check stopped
        // working or never ran.
        tests::expect(saw_progress.load(), "the load reads at least one inp file before cancellation");
        tests::expect(progress.files_done.load() < progress.files_total.load(), "cancellation stops the load before all files are read");
    }};
}
