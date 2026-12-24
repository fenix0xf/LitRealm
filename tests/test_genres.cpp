#include "pch.hpp"

#include "test_framework.hpp"

#include "ui/Genres.hpp"

#include <unordered_set>

namespace
{
    void test_genres_lookup()
    {
        const auto groups = ui::all_genre_groups();
        const auto genres = ui::all_genres();
        tests::expect(groups.size() >= 16, "expected standard FB2 genre groups");
        tests::expect(genres.size() >= 200, "expected standard FB2 genre catalog");

        std::unordered_set<std::string_view> seen_codes;
        for (const auto& g : genres)
        {
            tests::expect(seen_codes.insert(g.code).second, "duplicate genre code: " + std::string{g.code});
            tests::expect(!g.label_msgid.empty(), "empty genre label for: " + std::string{g.code});
            tests::expect(ui::lookup_genre_group(g.group_id).has_value(),
                          "unknown group_id for: " + std::string{g.code});
        }

        // Canonical lookup, case-insensitivity, and whitespace trimming.
        const auto sf = ui::lookup_genre("sf_space");
        tests::expect(sf.has_value(), "sf_space must exist");
        tests::expect(sf->group_id == "sf", "sf_space must belong to sf group");
        tests::expect(sf->label_msgid == "Space Opera", "sf_space label");

        const auto sf_upper = ui::lookup_genre("  SF_SPACE \t");
        tests::expect(sf_upper.has_value() && sf_upper->code == "sf_space", "case-insensitive trimmed lookup");

        const auto det = ui::lookup_genre("det_irony");
        tests::expect(det.has_value() && det->group_id == "detective", "det_irony belongs to detective");

        // Unknown genre fallback.
        tests::expect(!ui::lookup_genre("custom_unknown_genre_xyz").has_value(), "unknown genre returns nullopt");
        tests::expect(ui::genre_group_for("custom_unknown_genre_xyz") == "other", "unknown genre falls back to other");
        tests::expect(!ui::lookup_genre("").has_value(), "empty code returns nullopt");
        tests::expect(!ui::lookup_genre(std::string(80, 'a')).has_value(), "overlong code returns nullopt");

        tests::expect(ui::genre_display_label("sf_cyberpunk") == "Cyberpunk", "display label for known genre");
        tests::expect(ui::genre_display_label("  my_custom_tag ") == "my_custom_tag", "fallback to trimmed raw code");
        tests::expect(ui::genre_group_label("sf") == "Science Fiction & Fantasy", "group display label");

        const auto localized_map = ui::build_localized_genre_map();
        tests::expect(localized_map.size() == genres.size() + groups.size(), "localized map covers all genres and groups");
        tests::expect(localized_map.at("sf_litrpg") == "LitRPG", "localized map entry");
        tests::expect(localized_map.at("@group:sf") == "Science Fiction & Fantasy", "localized map group entry");
    }

    tests::test_adder reg_genres{"genres.catalog_and_lookup", test_genres_lookup};
}
