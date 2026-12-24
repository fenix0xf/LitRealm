#include "pch.hpp"

#include "test_framework.hpp"

#include "catalog_facets.hpp"
#include "ui/FacetIndex.hpp"
#include "user_library.hpp"

#include <wx/init.h>

#include <chrono>
#include <condition_variable>
#include <mutex>

namespace
{
    litrealm::book_item make_book(uint32_t                 id,
                                  std::string              author,
                                  std::string              title,
                                  std::vector<std::string> genres,
                                  std::string              lang       = "ru",
                                  std::string              ext        = "fb2",
                                  std::string              series     = "",
                                  bool                     is_deleted = false)
    {
        litrealm::book_item b;
        b.unique_id   = id;
        b.title       = std::move(title);
        b.genres      = std::move(genres);
        b.lang        = std::move(lang);
        b.file.ext    = std::move(ext);
        b.series.name = std::move(series);
        b.is_deleted  = is_deleted;
        if (!author.empty())
        {
            b.authors.emplace_back(std::string_view{author}, ',');
        }
        return b;
    }

    tests::test_adder facets_aggregation_and_query_ops{"facets.aggregation_and_query_ops", []
    {
        litrealm::book_collection col;
        (void)col.emplace(make_book(1, "Стругацкий,Аркадий,", "Пикник", {"sf", "sf_social"}, "ru", "fb2", "Мир Полудня", false));
        (void)col.emplace(make_book(2, "Стругацкий,Аркадий,", "Малыш", {"sf_space"}, "ru", "fb2", "Мир Полудня", false));
        (void)col.emplace(make_book(3, "Кристи,Агата,", "Десять негритят", {"det_classic"}, "en", "epub", "", false));
        (void)col.emplace(make_book(4, "Толкин,Джон,", "Хоббит", {"sf_fantasy"}, "en", "fb2", "Средиземье", true));

        // 1. Low-cardinality facets (active vs all vs deleted).
        const auto active_low = litrealm::build_low_cardinality_facets(col, litrealm::books_filter::active);
        tests::expect(active_low.languages.size() == 2 && active_low.languages[0].key == "ru" && active_low.languages[0].count == 2,
                      "active language counts sorted desc");
        tests::expect(active_low.formats.size() == 2 && active_low.formats[0].key == "fb2" && active_low.formats[0].count == 2,
                      "active format counts");

        const auto sf_it = std::ranges::find(active_low.genre_groups, "sf", &litrealm::genre_facet_group::group_id);
        tests::expect(sf_it != active_low.genre_groups.end() && sf_it->total_count == 2,
                      "book 1 with two sf subgenres counted ONCE in sf group total");

        const auto all_low = litrealm::build_low_cardinality_facets(col, litrealm::books_filter::all);
        const auto sf_all  = std::ranges::find(all_low.genre_groups, "sf", &litrealm::genre_facet_group::group_id);
        tests::expect(sf_all != all_low.genre_groups.end() && sf_all->total_count == 3,
                      "all filter includes deleted sf_fantasy book");

        // 2. genre_group: search operator (positive, negated, OR).
        const auto gg_sf = col.search("genre_group:sf");
        tests::expect(gg_sf.size() == 2, "genre_group:sf finds both active SF books");

        const auto gg_neg = col.search("lang:en -genre_group:sf", {.filter = litrealm::books_filter::all});
        tests::expect(gg_neg.size() == 1 && gg_neg.front().get().unique_id == 3,
                      "-genre_group:sf excludes SF books");

        const auto gg_or = col.search("genre_group:detective OR series:\"Мир Полудня\"");
        tests::expect(gg_or.size() == 3, "OR with genre_group: works");

        // 3. Authors & Series facets.
        const auto authors = litrealm::build_author_facets(col, litrealm::books_filter::active);
        tests::expect(authors.size() == 2 && authors[0].count == 2, "author facet counts");

        const auto series = litrealm::build_series_facets(col, litrealm::books_filter::active);
        tests::expect(series.size() == 1 && series[0].display == "Мир Полудня" && series[0].count == 2,
                      "series facet counts");

        // 4. My Library facets (ME-2).
        litrealm::user_library_store store;
        auto e1 = store.get_entry("k", col.data.at(1));
        e1.favorite = true;
        e1.status   = litrealm::reading_status::reading;
        e1.shelves  = {"Top", "SciFi"};
        e1.note     = "Must read";
        store.set_entry("k", e1);

        auto e4 = store.get_entry("k", col.data.at(4));
        e4.favorite = true;
        e4.shelves  = {"Top"};
        store.set_entry("k", e4);

        const auto uview   = store.build_view("k", col, 1);
        const auto ufacets = litrealm::build_user_library_facets(col, uview.get(), litrealm::books_filter::active);
        tests::expect(ufacets.favorites == 1 && ufacets.reading == 1 && ufacets.with_notes == 1 && ufacets.shelves.size() == 2,
                      "user library facets respect active filter (book 4 is deleted)");

        // 5. apply_facet_clause helpers (replace, append_and, append_negate, OR distribution).
        tests::expect(litrealm::apply_facet_clause("Толстой", "genre:sf", litrealm::facet_click_mode::replace) == "genre:sf",
                      "replace mode overwrites query");
        tests::expect(litrealm::apply_facet_clause("Толстой", "genre:sf", litrealm::facet_click_mode::append_and) == "Толстой genre:sf",
                      "append_and appends clause");
        tests::expect(litrealm::apply_facet_clause("Толстой", "genre:sf", litrealm::facet_click_mode::append_negate) == "Толстой -genre:sf",
                      "append_negate prefixes '-'");
        tests::expect(litrealm::apply_facet_clause("Толстой OR Азимов", "genre:sf", litrealm::facet_click_mode::append_and)
                          == "Толстой genre:sf OR Азимов genre:sf",
                      "append_and distributes clause across top-level OR branches");
        tests::expect(litrealm::apply_facet_clause("Толстой OR Азимов", "genre:love", litrealm::facet_click_mode::append_negate)
                          == "Толстой -genre:love OR Азимов -genre:love",
                      "append_negate distributes negated clause across top-level OR branches");
        tests::expect(litrealm::apply_facet_clause(R"(title:"A OR B")", "lang:ru", litrealm::facet_click_mode::append_and)
                          == R"(title:"A OR B" lang:ru)",
                      "OR inside quotes is not split");
    }};

    tests::test_adder facet_index_no_cross_kind_cancel{"facets.index_scheduling", []
    {
        wxInitializer initializer;
        if (!initializer.IsOk())
        {
            tests::skip("wxWidgets initialization failed");
            return;
        }

        auto col = std::make_shared<litrealm::book_collection>();
        for (uint32_t i = 1; i <= 300; ++i)
        {
            (void)col->emplace(make_book(i,
                                         std::format("Автор{},Иван,", i % 40),
                                         std::format("Книга {}", i),
                                         {"sf"},
                                         "ru",
                                         "fb2",
                                         std::format("Серия {}", i % 20)));
        }

        struct facet_sink : wxEvtHandler
        {
            std::mutex                                          mu;
            std::condition_variable                             cv;
            std::vector<std::shared_ptr<ui::facet_ready_payload>> received;

            void QueueEvent(wxEvent* event) override
            {
                std::unique_ptr<wxEvent> owned{event};
                if (owned->GetEventType() == EVT_FACETS_READY)
                {
                    auto* te = static_cast<wxThreadEvent*>(owned.get());
                    {
                        std::lock_guard lk{mu};
                        received.push_back(te->GetPayload<std::shared_ptr<ui::facet_ready_payload>>());
                    }
                    cv.notify_all();
                }
            }
        };

        facet_sink     sink;
        ui::FacetIndex index{&sink};

        // Reproduces the refresh race: authors job queued right before low_cardinality for the SAME (epoch, filter).
        // Both jobs must complete and deliver EVT_FACETS_READY without cancelling each other.
        index.request_authors(col, 1, litrealm::books_filter::active);
        index.request_low_cardinality(col, 1, litrealm::books_filter::active);

        bool got_authors = false;
        bool got_low     = false;
        {
            std::unique_lock lk{sink.mu};
            sink.cv.wait_for(lk, std::chrono::seconds{10}, [&]
            {
                got_authors = false;
                got_low     = false;
                for (const auto& p : sink.received)
                {
                    if (!p || p->library_epoch != 1) continue;
                    if (p->kind == ui::facet_kind::authors && p->list && !p->list->empty()) got_authors = true;
                    if (p->kind == ui::facet_kind::low_cardinality && p->low && !p->low->genre_groups.empty()) got_low = true;
                }
                return got_authors && got_low;
            });
        }

        tests::expect(got_authors, "FacetIndex delivers authors payload without being cancelled by low_cardinality");
        tests::expect(got_low, "FacetIndex delivers low_cardinality payload alongside authors");
        index.stop();
    }};
}
