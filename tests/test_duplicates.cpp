#include "pch.hpp"

#include "test_framework.hpp"

#include "ui/DuplicateGroup.hpp"

namespace
{
    litrealm::book_item make_edition(uint32_t    id,
                                     std::string author,
                                     std::string title,
                                     std::string lang       = "ru",
                                     std::string ext        = "fb2",
                                     uint64_t    size       = 1000,
                                     int8_t      rate       = 3,
                                     std::string date_str   = "2020-01-01",
                                     bool        is_deleted = false)
    {
        litrealm::book_item b;
        b.unique_id  = id;
        b.title      = std::move(title);
        b.lang       = std::move(lang);
        b.file.ext   = std::move(ext);
        b.file.size  = size;
        b.rate       = rate;
        b.is_deleted = is_deleted;
        if (!date_str.empty())
        {
            b.date = litrealm::book_date{date_str};
        }
        if (!author.empty())
        {
            b.authors.emplace_back(std::string_view{author}, ',');
        }
        return b;
    }

    tests::test_adder duplicates_canonical_and_boundaries{"duplicates.canonical_and_boundaries", []
    {
        // Priority: !deleted > rate > date > fb2 > epub > size > unique_id.
        auto del_hi  = make_edition(10, "Толстой,Лев,", "Война и мир", "ru", "fb2", 999999, 5, "2025-01-01", true);
        auto low_rt  = make_edition(11, "Толстой,Лев,", "Война и мир", "ru", "fb2", 999999, 3, "2025-01-01", false);
        auto old_dt  = make_edition(12, "Толстой,Лев,", "Война и мир", "ru", "fb2", 999999, 5, "2018-01-01", false);
        auto epub_ed = make_edition(13, "Толстой,Лев,", "Война и мир", "ru", "epub", 999999, 5, "2022-01-01", false);
        auto sml_fb2 = make_edition(14, "Толстой,Лев,", "Война и мир", "ru", "fb2", 2000, 5, "2022-01-01", false);
        auto best    = make_edition(15, "Толстой,Л.,", "Война и мир", "ru", "fb2", 5000, 5, "2022-01-01", false);

        // Different initial on same surname must NOT merge (Толстой Алексей vs Толстой Лев).
        auto alexey  = make_edition(20, "Толстой,Алексей,", "Война и мир", "ru", "fb2", 5000, 5, "2022-01-01", false);
        // Different language must NOT merge.
        auto en_ed   = make_edition(21, "Толстой,Лев,", "Война и мир", "en", "fb2", 5000, 5, "2022-01-01", false);
        // Missing author or missing title must NOT merge with each other.
        auto no_auth1 = make_edition(30, "", "Безымянная", "ru");
        auto no_auth2 = make_edition(31, "", "Безымянная", "ru");
        auto no_tit1  = make_edition(32, "Иванов,Иван,", "", "ru");
        auto no_tit2  = make_edition(33, "Иванов,Иван,", "", "ru");

        std::vector<const litrealm::book_item*> all{
            &del_hi, &low_rt, &old_dt, &epub_ed, &sml_fb2, &best,
            &alexey, &en_ed, &no_auth1, &no_auth2, &no_tit1, &no_tit2};

        const auto res = ui::group_duplicates(all);
        tests::expect(res.canonical_books.size() == 7, "12 books collapse to 7 canonical entries");
        tests::expect(res.hidden_count == 5, "5 duplicate editions hidden");
        tests::expect(res.edition_groups.size() == 1, "edition_groups allocated ONLY for groups with size > 1");

        const auto it = res.edition_groups.find(15);
        tests::expect(it != res.edition_groups.end() && it->second.size() == 6,
                      "canonical edition 15 ('Л.') merges with 'Лев' and holds all 6 editions");
        if (it != res.edition_groups.end())
        {
            tests::expect(it->second[0]->unique_id == 15
                              && it->second[1]->unique_id == 14
                              && it->second[2]->unique_id == 13
                              && it->second[3]->unique_id == 12
                              && it->second[4]->unique_id == 11
                              && it->second[5]->unique_id == 10,
                          "editions within group are sorted by strict canonical priority");
        }

        // Cooperative cancellation.
        std::atomic<bool> cancel{true};
        const auto cancelled = ui::group_duplicates(all, &cancel);
        tests::expect(cancelled.canonical_books.empty(), "cancelled group_duplicates returns empty");
    }};
}
