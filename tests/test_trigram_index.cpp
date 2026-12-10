#include "pch.hpp"

#include "test_framework.hpp"

#include "books_common.hpp"

namespace
{
    litrealm::book_item make_book(uint32_t id, std::string title)
    {
        litrealm::book_item book;

        book.unique_id = id;
        book.title     = std::move(title);
        book.rate      = 0;

        return book;
    }

    bool contains(const std::vector<uint32_t>& ids, uint32_t id)
    {
        return std::ranges::find(ids, id) != ids.end();
    }

    tests::test_adder trigram_packing{"trigram.packing", []
    {
        litrealm::u8trigram one{std::array<char32_t, 3>{0x41, 0x42, 0x43}};

        tests::expect(one.cp0() == 0x41 && one.cp1() == 0x42 && one.cp2() == 0x43, "codepoint roundtrip");
        tests::expect(sizeof(litrealm::u8trigram) == sizeof(uint64_t), "u8trigram is 8 bytes");

        litrealm::u8trigram two{std::array<char32_t, 3>{0x41, 0x42, 0x43}};

        tests::expect(one == two, "equal trigrams compare equal");
        tests::expect(one.u64() == two.u64(), "equal trigrams share the packed value");

        litrealm::u8trigram edges{std::array<char32_t, 3>{0, 0x10FFFF, 0x41}};

        tests::expect(edges.cp0() == 0 && edges.cp1() == 0x10FFFF && edges.cp2() == 0x41,
                      "codepoints at the 21-bit boundaries roundtrip");
    }};

    tests::test_adder trigram_no_false_negative{"trigram.no_false_negative", []
    {
        litrealm::book_index index;

        index.add(make_book(1, "abcdef"));
        index.add(make_book(2, "Стругацкий"));
        index.add(make_book(3, "xyz"));

        tests::expect(contains(index.search("bcd"), 1), "bcd must find book 1");
        tests::expect(contains(index.search("cde"), 1), "cde must find book 1");
        tests::expect(contains(index.search("Стругацкий"), 2), "full cyrillic query must find book 2");
        tests::expect(contains(index.search("ругац"), 2), "cyrillic substring must find book 2");
        tests::expect(contains(index.search("xyz"), 3), "xyz must find book 3");
    }};

    tests::test_adder trigram_casefold{"trigram.casefold", []
    {
        litrealm::book_index index;

        index.add(make_book(1, "Стругацкий"));

        tests::expect(contains(index.search("СТРУГАЦКИЙ"), 1), "uppercase query must find book");
        tests::expect(contains(index.search("стругацкий"), 1), "lowercase query must find book");
    }};

    tests::test_adder trigram_short_query{"trigram.short_query", []
    {
        litrealm::book_index index;

        index.add(make_book(1, "abcdef"));

        tests::expect(index.search("ab").empty(), "2-byte query returns empty");
        tests::expect(index.search("").empty(), "empty query returns empty");
    }};

    tests::test_adder trigram_window_symmetry{"trigram.window_symmetry", []
    {
        litrealm::book_index index;

        index.add(make_book(1, "abcdef"));
        index.add(make_book(2, "abcxxxdef"));

        const auto ids = index.search("abcdef");

        tests::expect(contains(ids, 1), "query 'abcdef' must return the truly containing book 1");
        tests::expect(!contains(ids, 2), "query 'abcdef' must not return 'abcxxxdef' (add/search windows must match)");
    }};
}
