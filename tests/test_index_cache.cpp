#include "pch.hpp"

#include "test_framework.hpp"
#include "test_support.hpp"

#include "inpx/index_cache.hpp"
#include "inpx/inpx_loader.hpp"

namespace
{
    tests::test_adder index_cache_roundtrip{"index_cache.roundtrip_and_invalidation", []
    {
        auto undated = tests::make_default_fields("8003", "Без даты");
        undated[10]  = ""; // DATE

        const auto inpx_path = tests::write_temp_inpx("cache_test.inpx",
        {
            {"collection.info", "Cache Test Collection\n"},
            {"version.info", "2026-12\n"},
            {"a.inp",
             tests::make_inp_line(tests::make_default_fields("8001", "Звездный путь")) + "\n"
                 + tests::make_inp_line(tests::make_default_fields("8002", "Солярис")) + "\n"
                 + tests::make_inp_line(undated) + "\n"},
        });

        std::error_code ec;
        const auto      cache_dir  = std::filesystem::temp_directory_path() / "litrealm_tests" / "index_cache";
        std::filesystem::remove_all(cache_dir, ec);
        const auto cache_path = litrealm::index_cache_path(inpx_path, cache_dir);

        litrealm::inpx_loader loader;
        auto                  original = loader.load(inpx_path);
        tests::expect(original.has_value(), "load original .inpx must succeed");

        if (original)
        {
            const auto saved = litrealm::save_index_cache(*original, cache_path);
            tests::expect(saved.has_value(), std::format("save_index_cache must succeed: {}", saved ? "" : saved.error()));

            auto cached = litrealm::load_index_cache(inpx_path, cache_path);
            tests::expect(cached.has_value(), std::format("load_index_cache must succeed: {}", cached ? "" : cached.error()));

            if (cached)
            {
                tests::expect(cached->collection_name == original->collection_name, "collection_name preserved");
                tests::expect(cached->version == original->version, "version preserved");
                tests::expect(cached->data.size() == original->data.size(), "book count preserved");
                tests::expect(cached->source_archives == original->source_archives, "source_archives preserved");

                const auto found = cached->search("солярис");
                tests::expect(found.size() == 1 && found.front().get().unique_id == 8002,
                              "trigram search works on cached index");

                const auto it_dated   = cached->data.find(8001);
                const auto it_undated = cached->data.find(8003);
                tests::expect(it_dated != cached->data.end() && it_dated->second.date.is_valid(),
                              "valid date preserved across cache roundtrip");
                tests::expect(it_undated != cached->data.end() && !it_undated->second.date.is_valid(),
                              "invalid/missing date stays invalid across cache roundtrip");
            }

            // Bit-flip in payload must be rejected by CRC32.
            {
                std::fstream f{cache_path, std::ios::in | std::ios::out | std::ios::binary};
                f.seekg(48);
                char b{};
                f.read(&b, 1);
                b ^= static_cast<char>(0xFF);
                f.seekp(48);
                f.write(&b, 1);
            }

            const auto corrupted = litrealm::load_index_cache(inpx_path, cache_path);
            tests::expect(!corrupted.has_value(), "bit-flipped cache payload is rejected by CRC32");

            // Re-save valid cache, then modify .inpx mtime -> must invalidate.
            tests::expect(litrealm::save_index_cache(*original, cache_path).has_value(), "re-save valid cache");
            const auto old_mtime = std::filesystem::last_write_time(inpx_path, ec);
            std::filesystem::last_write_time(inpx_path, old_mtime + std::chrono::seconds(5), ec);

            const auto stale = litrealm::load_index_cache(inpx_path, cache_path);
            tests::expect(!stale.has_value(), "mtime change invalidates cache");
        }

        std::filesystem::remove_all(cache_dir, ec);
        std::filesystem::remove(inpx_path, ec);
    }};
}
