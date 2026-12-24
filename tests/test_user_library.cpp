#include "pch.hpp"

#include "test_framework.hpp"

#include "json_lite.hpp"
#include "user_library.hpp"

#include <fstream>

namespace
{
    litrealm::book_item make_book(uint32_t id, std::string author, std::string title)
    {
        litrealm::book_item b;
        b.unique_id = id;
        b.title     = std::move(title);
        if (!author.empty())
        {
            b.authors.emplace_back(std::string_view{author}, ',');
        }
        return b;
    }

    tests::test_adder json_roundtrip{"user_library.json_roundtrip", []
    {
        litrealm::json_value::object_t obj;
        obj.emplace_back("str", litrealm::json_value{"Привет \"мир\"\\\n\t\x01"});
        obj.emplace_back("int", litrealm::json_value{int64_t{-42}});
        obj.emplace_back("bool", litrealm::json_value{true});
        obj.emplace_back("null", litrealm::json_value{nullptr});

        litrealm::json_value::array_t arr;
        arr.emplace_back("a");
        arr.emplace_back(123);
        obj.emplace_back("arr", litrealm::json_value{std::move(arr)});

        const std::string encoded = litrealm::serialize_json(litrealm::json_value{std::move(obj)}, true);
        const auto        decoded = litrealm::parse_json(encoded);
        tests::expect(decoded.has_value() && decoded->is_object(), "valid JSON round-trips");

        if (decoded)
        {
            const auto* s = decoded->find("str");
            tests::expect(s && s->as_string() && *s->as_string() == "Привет \"мир\"\\\n\t\x01",
                          "unicode and control escapes preserved");
            const auto* iv = decoded->find("int");
            tests::expect(iv && iv->as_int() && *iv->as_int() == -42, "signed int64 preserved");
            const auto* bv = decoded->find("bool");
            tests::expect(bv && bv->as_bool() && *bv->as_bool(), "bool preserved");
        }

        // Surrogate pair decode (\uD83D\uDE00 -> U+1F600 UTF-8).
        const auto emoji = litrealm::parse_json("\"\\uD83D\\uDE00\"");
        tests::expect(emoji.has_value() && emoji->as_string() && *emoji->as_string() == "\xF0\x9F\x98\x80",
                      "UTF-16 surrogate pair decoded to UTF-8");

        // Corrupt JSON rejected cleanly.
        tests::expect(!litrealm::parse_json("{\"a\": [1, 2}").has_value(), "malformed JSON rejected");
        tests::expect(!litrealm::parse_json("{\"a\": 1} trailing").has_value(), "trailing garbage rejected");
    }};

    tests::test_adder user_library_store_and_search{"user_library.store_fallback_and_search", []
    {
        // Collection key strips date stamps and falls back cleanly when collection_name is empty/legacy.
        const auto k1 = litrealm::user_library_store::make_collection_key("Flibusta FB2 Local 20261101", "/lib/flibusta.inpx");
        const auto k2 = litrealm::user_library_store::make_collection_key("Flibusta FB2 Local 2026-12-01", "/lib/other.inpx");
        tests::expect(k1 == k2 && k1 == "flibusta fb2 local", "monthly INPX updates share one collection_key");

        const auto k3 = litrealm::user_library_store::make_collection_key("", "/lib/MyArchive_2025-01-10.inpx");
        const auto k4 = litrealm::user_library_store::make_collection_key("Unknown collection info", "/lib/MyArchive_20260101.inpx");
        tests::expect(k3 == k4 && k3 == "myarchive", "empty and legacy Unknown collection info fall back to .inpx stem");

        litrealm::book_collection col_v1;
        (void)col_v1.emplace(make_book(100, "Толстой,Лев,Николаевич", "Война и мир"));
        (void)col_v1.emplace(make_book(200, "Булгаков,Михаил,Афанасьевич", "Мастер и Маргарита"));
        (void)col_v1.emplace(make_book(300, "Стругацкий,Аркадий,Натанович", "Пикник на обочине"));

        litrealm::user_library_store store;

        auto e1 = store.get_entry(k1, col_v1.data.at(100));
        e1.favorite    = true;
        e1.status      = litrealm::reading_status::read;
        e1.user_rating = 5;
        e1.shelves     = {"Классика", "  классика ", "Избранное"}; // duplicate normalized shelf
        e1.note        = "Перечитать весной";
        store.set_entry(k1, e1);

        auto e2 = store.get_entry(k1, col_v1.data.at(200));
        e2.status      = litrealm::reading_status::reading;
        e2.user_rating = 4;
        e2.shelves     = {"Классика"};
        store.set_entry(k1, e2);

        const auto tmp_dir = std::filesystem::temp_directory_path() / "litrealm_tests" / "user_lib";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        const auto json_path = tmp_dir / "user_library.json";

        tests::expect(store.save(json_path).has_value(), "atomic JSON save succeeds");

        auto reloaded = litrealm::user_library_store::load(json_path);
        tests::expect(reloaded.has_value(), "JSON reload succeeds");
        if (reloaded)
        {
            const auto view_v1 = reloaded->build_view(k1, col_v1, 1);
            tests::expect(view_v1->entries.size() == 2, "both entries matched by libid");
            tests::expect(view_v1->find(100)->shelves.size() == 2, "duplicate shelf deduplicated");

            // Search operators: fav, status, shelf, urate, has:note, negation, OR.
            const auto r_fav = col_v1.search("fav:1", {.user_data = view_v1});
            tests::expect(r_fav.size() == 1 && r_fav.front().get().unique_id == 100, "fav:1 matches favorite");

            const auto r_status = col_v1.search("status:reading", {.user_data = view_v1});
            tests::expect(r_status.size() == 1 && r_status.front().get().unique_id == 200, "status:reading matches");

            const auto r_shelf = col_v1.search("shelf:\"классика\"", {.user_data = view_v1});
            tests::expect(r_shelf.size() == 2, "shelf: matches case-insensitively");

            const auto r_urate = col_v1.search("urate:5", {.user_data = view_v1});
            tests::expect(r_urate.size() == 1 && r_urate.front().get().unique_id == 100, "urate:5 matches");

            const auto r_note = col_v1.search("has:note", {.user_data = view_v1});
            tests::expect(r_note.size() == 1 && r_note.front().get().unique_id == 100, "has:note matches");

            const auto r_neg = col_v1.search("shelf:\"Классика\" -fav:1", {.user_data = view_v1});
            tests::expect(r_neg.size() == 1 && r_neg.front().get().unique_id == 200, "negated -fav:1 works");

            const auto r_or = col_v1.search("has:note OR status:reading", {.user_data = view_v1});
            tests::expect(r_or.size() == 2, "OR across user-data operators works");

            // Simulate INPX update where book 100 changed its libid to 9100 -> fingerprint fallback matches it!
            litrealm::book_collection col_v2;
            (void)col_v2.emplace(make_book(9100, "Толстой,Лев,Николаевич", "Война и мир"));
            (void)col_v2.emplace(make_book(200, "Булгаков,Михаил,Афанасьевич", "Мастер и Маргарита"));

            std::vector<std::pair<litrealm::book_item::book_id, litrealm::book_item::book_id>> remapped;
            const auto view_v2 = reloaded->build_view(k1, col_v2, 2, nullptr, &remapped);
            tests::expect(view_v2->find(9100) != nullptr && view_v2->find(9100)->favorite
                              && view_v2->find(9100)->note == "Перечитать весной",
                          "fingerprint fallback restores entry when libid changes");
            tests::expect(view_v2->find(200) != nullptr && view_v2->find(200)->status == litrealm::reading_status::reading,
                          "exact libid entry stays matched");
            tests::expect(remapped.size() == 1 && remapped.front().first == 100 && remapped.front().second == 9100,
                          "build_view reports remapped libids");

            reloaded->remap_entry_libids(k1, remapped);
            auto edited = reloaded->get_entry(k1, col_v2.data.at(9100));
            tests::expect(edited.favorite && edited.note == "Перечитать весной" && edited.user_rating == 5,
                          "editing remapped entry keeps existing metadata");
            edited.status = litrealm::reading_status::read;
            reloaded->set_entry(k1, edited);
            const auto view_v3 = reloaded->build_view(k1, col_v2, 3);
            tests::expect(view_v3->find(9100) != nullptr && view_v3->find(9100)->status == litrealm::reading_status::read
                              && view_v3->find(9100)->note == "Перечитать весной"
                              && view_v3->find(100) == nullptr,
                          "edited remapped entry persists under the new libid");

            // Immutable snapshot isolation: mutating store must not alter view_v1.
            reloaded->set_entry(k1, litrealm::user_book_entry{.libid = 100});
            tests::expect(view_v1->find(100) != nullptr && view_v1->find(100)->favorite,
                          "previous user_library_view snapshot remains immutable after store edit");

            // Duplicate libid entries in JSON resolve deterministically to the last one.
            {
                std::ofstream dup{json_path, std::ios::binary | std::ios::trunc};
                dup << R"({"version":1,"collections":{"dup":[{"libid":100,"favorite":true},{"libid":100,"status":"read"}]}})";
            }
            auto dup_store = litrealm::user_library_store::load(json_path);
            tests::expect(dup_store.has_value(), "duplicate libid JSON loads");
            if (dup_store)
            {
                const auto entry = dup_store->get_entry("dup", col_v1.data.at(100));
                tests::expect(!entry.favorite && entry.status == litrealm::reading_status::read,
                              "duplicate libid entries keep the last value consistently");
            }

            // Chained (100->200, 200->300) and swapped (10<->20) ID remaps apply simultaneously without drops.
            litrealm::user_library_store remap_store;
            remap_store.set_entry("c", litrealm::user_book_entry{.libid = 100, .favorite = true, .note = "n100"});
            remap_store.set_entry("c", litrealm::user_book_entry{.libid = 200, .note = "n200"});
            remap_store.set_entry("c", litrealm::user_book_entry{.libid = 10, .note = "n10"});
            remap_store.set_entry("c", litrealm::user_book_entry{.libid = 20, .note = "n20"});
            const std::array<std::pair<uint32_t, uint32_t>, 4> batch{{{100, 200}, {200, 300}, {10, 20}, {20, 10}}};
            remap_store.remap_entry_libids("c", batch);

            litrealm::book_item probe;
            probe.unique_id = 200;
            tests::expect(remap_store.get_entry("c", probe).note == "n100", "chained remap 100->200 applied");
            probe.unique_id = 300;
            tests::expect(remap_store.get_entry("c", probe).note == "n200", "chained remap 200->300 applied");
            probe.unique_id = 20;
            tests::expect(remap_store.get_entry("c", probe).note == "n10", "swapped remap 10->20 applied");
            probe.unique_id = 10;
            tests::expect(remap_store.get_entry("c", probe).note == "n20", "swapped remap 20->10 applied");
        }

        // Corrupt JSON file returns error.
        {
            std::ofstream bad{json_path, std::ios::binary | std::ios::trunc};
            bad << "{corrupt";
        }
        tests::expect(!litrealm::user_library_store::load(json_path).has_value(), "corrupt file returns error");

        std::filesystem::remove_all(tmp_dir, ec);
    }};
}
