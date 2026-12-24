#include "pch.hpp"

#include "ui/Genres.hpp"

#include "ui/Format.hpp"

#include <algorithm>
#include <array>

namespace ui
{
    namespace
    {
        constexpr std::array<genre_group_entry, 16> k_groups{{
            {"sf", wxTRANSLATE("Science Fiction & Fantasy")},
            {"detective", wxTRANSLATE("Detective & Thriller")},
            {"prose", wxTRANSLATE("Prose")},
            {"love", wxTRANSLATE("Romance")},
            {"adventure", wxTRANSLATE("Adventure")},
            {"children", wxTRANSLATE("Children's")},
            {"poetry", wxTRANSLATE("Poetry & Drama")},
            {"antique", wxTRANSLATE("Antique & Classics")},
            {"science", wxTRANSLATE("Science & Education")},
            {"computers", wxTRANSLATE("Computers & Internet")},
            {"reference", wxTRANSLATE("Reference")},
            {"religion", wxTRANSLATE("Religion & Esoterics")},
            {"humor", wxTRANSLATE("Humor")},
            {"home", wxTRANSLATE("Home & Hobby")},
            {"nonfiction", wxTRANSLATE("Nonfiction & Documentary")},
            {"other", wxTRANSLATE("Other")},
        }};

        // Sorted lexicographically by `code` (lowercase ASCII) for O(log N) lookup.
        // Covers standard FictionBook 2.x and common Flibusta/Librusec genre codes.
        constexpr auto k_genres = std::to_array<genre_entry>({
            {"adv_animal", "adventure", wxTRANSLATE("Nature & Animals")},
            {"adv_geo", "adventure", wxTRANSLATE("Travel & Geography")},
            {"adv_history", "adventure", wxTRANSLATE("Historical Adventure")},
            {"adv_indian", "adventure", wxTRANSLATE("Native American Adventure")},
            {"adv_maritime", "adventure", wxTRANSLATE("Maritime Adventure")},
            {"adv_modern", "adventure", wxTRANSLATE("Modern Adventure")},
            {"adv_story", "adventure", wxTRANSLATE("Adventure Stories")},
            {"adv_western", "adventure", wxTRANSLATE("Western")},
            {"adventure", "adventure", wxTRANSLATE("Adventure")},
            {"antique", "antique", wxTRANSLATE("Antique Literature")},
            {"antique_ant", "antique", wxTRANSLATE("Ancient Literature")},
            {"antique_east", "antique", wxTRANSLATE("Ancient Eastern Literature")},
            {"antique_european", "antique", wxTRANSLATE("Ancient European Literature")},
            {"antique_myths", "antique", wxTRANSLATE("Myths, Legends & Epics")},
            {"antique_russian", "antique", wxTRANSLATE("Old Russian Literature")},
            {"aphorism_quote", "other", wxTRANSLATE("Aphorisms & Quotes")},
            {"architecture_book", "nonfiction", wxTRANSLATE("Architecture")},
            {"art_criticism", "nonfiction", wxTRANSLATE("Art Criticism")},
            {"art_world_culture", "nonfiction", wxTRANSLATE("World Culture & Art")},
            {"astrology", "religion", wxTRANSLATE("Astrology")},
            {"auto_business", "nonfiction", wxTRANSLATE("Business & Finance")},
            {"auto_regulations", "home", wxTRANSLATE("Traffic Regulations")},
            {"banking", "nonfiction", wxTRANSLATE("Banking")},
            {"child_adv", "children", wxTRANSLATE("Children's Adventure")},
            {"child_classical", "children", wxTRANSLATE("Children's Classics")},
            {"child_det", "children", wxTRANSLATE("Children's Detective")},
            {"child_education", "children", wxTRANSLATE("Children's Educational")},
            {"child_folklore", "children", wxTRANSLATE("Children's Folklore")},
            {"child_prose", "children", wxTRANSLATE("Children's Prose")},
            {"child_sf", "children", wxTRANSLATE("Children's Sci-Fi & Fantasy")},
            {"child_tale", "children", wxTRANSLATE("Fairy Tales")},
            {"child_tale_rus", "children", wxTRANSLATE("Russian Fairy Tales")},
            {"child_verse", "children", wxTRANSLATE("Children's Poetry")},
            {"children", "children", wxTRANSLATE("Children's Literature")},
            {"cine", "nonfiction", wxTRANSLATE("Cinema")},
            {"comedy", "poetry", wxTRANSLATE("Comedy")},
            {"comics", "other", wxTRANSLATE("Comics & Manga")},
            {"comp_db", "computers", wxTRANSLATE("Databases")},
            {"comp_dsp", "computers", wxTRANSLATE("Digital Signal Processing")},
            {"comp_hard", "computers", wxTRANSLATE("Computer Hardware")},
            {"comp_osnet", "computers", wxTRANSLATE("OS & Networking")},
            {"comp_programming", "computers", wxTRANSLATE("Programming")},
            {"comp_soft", "computers", wxTRANSLATE("Software")},
            {"comp_www", "computers", wxTRANSLATE("Internet & Web")},
            {"computers", "computers", wxTRANSLATE("Computers")},
            {"design", "nonfiction", wxTRANSLATE("Art & Design")},
            {"det_action", "detective", wxTRANSLATE("Action")},
            {"det_classic", "detective", wxTRANSLATE("Classic Detective")},
            {"det_cozy", "detective", wxTRANSLATE("Cozy Mystery")},
            {"det_crime", "detective", wxTRANSLATE("Crime Detective")},
            {"det_espionage", "detective", wxTRANSLATE("Espionage")},
            {"det_hard", "detective", wxTRANSLATE("Hard-Boiled Detective")},
            {"det_history", "detective", wxTRANSLATE("Historical Detective")},
            {"det_irony", "detective", wxTRANSLATE("Ironic Detective")},
            {"det_maniac", "detective", wxTRANSLATE("Maniacs & Serial Killers")},
            {"det_police", "detective", wxTRANSLATE("Police Procedural")},
            {"det_political", "detective", wxTRANSLATE("Political Detective")},
            {"det_su", "detective", wxTRANSLATE("Soviet Detective")},
            {"detective", "detective", wxTRANSLATE("Detective")},
            {"dissident", "nonfiction", wxTRANSLATE("Dissident Literature")},
            {"drama", "poetry", wxTRANSLATE("Drama")},
            {"drama_antique", "antique", wxTRANSLATE("Antique Drama")},
            {"dramaturgy", "poetry", wxTRANSLATE("Dramaturgy")},
            {"economics", "nonfiction", wxTRANSLATE("Economics")},
            {"economics_ref", "reference", wxTRANSLATE("Economics Reference")},
            {"epic", "poetry", wxTRANSLATE("Epic Poetry")},
            {"epistolary_fiction", "prose", wxTRANSLATE("Epistolary Fiction")},
            {"equ_history", "nonfiction", wxTRANSLATE("History of Technology")},
            {"essay", "nonfiction", wxTRANSLATE("Essays")},
            {"extreem", "home", wxTRANSLATE("Extreme Sports")},
            {"fairy_fantasy", "sf", wxTRANSLATE("Mythological Fantasy")},
            {"fanfiction", "other", wxTRANSLATE("Fanfiction")},
            {"fantasy_alt_hist", "sf", wxTRANSLATE("Alternate History Fantasy")},
            {"folk_songs", "poetry", wxTRANSLATE("Folk Songs")},
            {"folk_tale", "children", wxTRANSLATE("Folk Tales")},
            {"folklore", "antique", wxTRANSLATE("Folklore")},
            {"foreign_antique", "antique", wxTRANSLATE("Foreign Classics")},
            {"foreign_children", "children", wxTRANSLATE("Foreign Children's Literature")},
            {"foreign_contemporary", "prose", wxTRANSLATE("Foreign Contemporary Prose")},
            {"foreign_prose", "prose", wxTRANSLATE("Foreign Prose")},
            {"foreign_sf", "sf", wxTRANSLATE("Foreign Sci-Fi")},
            {"geo_guides", "reference", wxTRANSLATE("Travel Guides")},
            {"gothic_novel", "prose", wxTRANSLATE("Gothic Novel")},
            {"great_story", "prose", wxTRANSLATE("Novella")},
            {"home", "home", wxTRANSLATE("Home & Family")},
            {"home_collecting", "home", wxTRANSLATE("Collecting")},
            {"home_cooking", "home", wxTRANSLATE("Cooking")},
            {"home_crafts", "home", wxTRANSLATE("Crafts & Hobbies")},
            {"home_diy", "home", wxTRANSLATE("DIY & Repair")},
            {"home_entertain", "home", wxTRANSLATE("Entertainment & Games")},
            {"home_garden", "home", wxTRANSLATE("Gardening")},
            {"home_health", "home", wxTRANSLATE("Health")},
            {"home_pets", "home", wxTRANSLATE("Pets")},
            {"home_sex", "home", wxTRANSLATE("Erotica & Sex")},
            {"home_sport", "home", wxTRANSLATE("Sports")},
            {"hronoopera", "sf", wxTRANSLATE("Chrono-Opera")},
            {"humor", "humor", wxTRANSLATE("Humor")},
            {"humor_anecdote", "humor", wxTRANSLATE("Jokes & Anecdotes")},
            {"humor_fantasy", "humor", wxTRANSLATE("Humorous Fantasy")},
            {"humor_prose", "humor", wxTRANSLATE("Humorous Prose")},
            {"humor_satire", "humor", wxTRANSLATE("Satire")},
            {"humor_verse", "humor", wxTRANSLATE("Humorous Poetry")},
            {"in_verse", "poetry", wxTRANSLATE("Fiction in Verse")},
            {"job_hunting", "nonfiction", wxTRANSLATE("Career & Job Hunting")},
            {"limerick", "poetry", wxTRANSLATE("Limericks & Short Verse")},
            {"literature_18", "antique", wxTRANSLATE("18th Century Literature")},
            {"literature_19", "antique", wxTRANSLATE("19th Century Literature")},
            {"literature_20", "prose", wxTRANSLATE("20th Century Literature")},
            {"love", "love", wxTRANSLATE("Romance")},
            {"love_contemporary", "love", wxTRANSLATE("Contemporary Romance")},
            {"love_detective", "love", wxTRANSLATE("Romantic Suspense")},
            {"love_erotica", "love", wxTRANSLATE("Erotica")},
            {"love_hard", "love", wxTRANSLATE("Explicit Erotica")},
            {"love_history", "love", wxTRANSLATE("Historical Romance")},
            {"love_sf", "love", wxTRANSLATE("Sci-Fi & Fantasy Romance")},
            {"love_short", "love", wxTRANSLATE("Short Romance")},
            {"lyrics", "poetry", wxTRANSLATE("Lyric Poetry")},
            {"management", "nonfiction", wxTRANSLATE("Management")},
            {"marketing", "nonfiction", wxTRANSLATE("Marketing & PR")},
            {"military", "nonfiction", wxTRANSLATE("Military Affairs")},
            {"military_history", "nonfiction", wxTRANSLATE("Military History")},
            {"military_special", "nonfiction", wxTRANSLATE("Special Forces & Intelligence")},
            {"military_weapon", "nonfiction", wxTRANSLATE("Weapons & Armament")},
            {"modern_tale", "children", wxTRANSLATE("Modern Fairy Tales")},
            {"music", "nonfiction", wxTRANSLATE("Music")},
            {"network_literature", "other", wxTRANSLATE("Web Fiction")},
            {"nonf_biography", "nonfiction", wxTRANSLATE("Biographies & Memoirs")},
            {"nonf_criticism", "nonfiction", wxTRANSLATE("Literary Criticism")},
            {"nonf_military", "nonfiction", wxTRANSLATE("Military Documentary")},
            {"nonf_publicism", "nonfiction", wxTRANSLATE("Journalism & Publicism")},
            {"nonfiction", "nonfiction", wxTRANSLATE("Nonfiction")},
            {"notes", "nonfiction", wxTRANSLATE("Diaries & Notes")},
            {"org_behavior", "nonfiction", wxTRANSLATE("Organizational Behavior")},
            {"other", "other", wxTRANSLATE("Other")},
            {"painting", "nonfiction", wxTRANSLATE("Painting & Graphics")},
            {"palindromes", "poetry", wxTRANSLATE("Palindromes")},
            {"periodic", "other", wxTRANSLATE("Periodicals & Magazines")},
            {"personal_finance", "nonfiction", wxTRANSLATE("Personal Finance")},
            {"poem", "poetry", wxTRANSLATE("Narrative Poem")},
            {"poetry", "poetry", wxTRANSLATE("Poetry")},
            {"poetry_classical", "poetry", wxTRANSLATE("Classical Poetry")},
            {"poetry_east", "poetry", wxTRANSLATE("Eastern Poetry")},
            {"poetry_for_classical", "poetry", wxTRANSLATE("Foreign Classical Poetry")},
            {"poetry_for_modern", "poetry", wxTRANSLATE("Foreign Modern Poetry")},
            {"poetry_modern", "poetry", wxTRANSLATE("Modern Poetry")},
            {"poetry_rus_classical", "poetry", wxTRANSLATE("Russian Classical Poetry")},
            {"poetry_rus_modern", "poetry", wxTRANSLATE("Russian Modern Poetry")},
            {"popadancy", "sf", wxTRANSLATE("Portal Fantasy & Time Travel")},
            {"popular_business", "nonfiction", wxTRANSLATE("Popular Business")},
            {"prose", "prose", wxTRANSLATE("Prose")},
            {"prose_abs", "prose", wxTRANSLATE("Absurdist Fiction")},
            {"prose_classic", "prose", wxTRANSLATE("Classical Prose")},
            {"prose_contemporary", "prose", wxTRANSLATE("Contemporary Prose")},
            {"prose_counter", "prose", wxTRANSLATE("Counterculture")},
            {"prose_game", "other", wxTRANSLATE("Gamebooks")},
            {"prose_history", "prose", wxTRANSLATE("Historical Fiction")},
            {"prose_magic", "prose", wxTRANSLATE("Magical Realism")},
            {"prose_military", "prose", wxTRANSLATE("War Fiction")},
            {"prose_neformatny", "prose", wxTRANSLATE("Experimental Prose")},
            {"prose_rus_classic", "prose", wxTRANSLATE("Russian Classical Prose")},
            {"prose_su_classics", "prose", wxTRANSLATE("Soviet Classical Prose")},
            {"psy_altruism", "science", wxTRANSLATE("Altruism & Ethics")},
            {"psy_childs", "science", wxTRANSLATE("Child Psychology")},
            {"psy_generic", "science", wxTRANSLATE("General Psychology")},
            {"psy_personal", "science", wxTRANSLATE("Self-Improvement")},
            {"psy_sex_and_family", "science", wxTRANSLATE("Family Psychology")},
            {"psy_social", "science", wxTRANSLATE("Social Psychology")},
            {"psy_theraphy", "science", wxTRANSLATE("Psychotherapy")},
            {"ref_dict", "reference", wxTRANSLATE("Dictionaries")},
            {"ref_encyc", "reference", wxTRANSLATE("Encyclopedias")},
            {"ref_guide", "reference", wxTRANSLATE("Guides & Manuals")},
            {"ref_ref", "reference", wxTRANSLATE("Reference Books")},
            {"reference", "reference", wxTRANSLATE("Reference")},
            {"religion", "religion", wxTRANSLATE("Religion")},
            {"religion_budda", "religion", wxTRANSLATE("Buddhism")},
            {"religion_catholicism", "religion", wxTRANSLATE("Catholicism")},
            {"religion_christianity", "religion", wxTRANSLATE("Christianity")},
            {"religion_esoterics", "religion", wxTRANSLATE("Esoterics")},
            {"religion_hinduism", "religion", wxTRANSLATE("Hinduism")},
            {"religion_islam", "religion", wxTRANSLATE("Islam")},
            {"religion_judaism", "religion", wxTRANSLATE("Judaism")},
            {"religion_orthodoxy", "religion", wxTRANSLATE("Orthodoxy")},
            {"religion_paganism", "religion", wxTRANSLATE("Paganism")},
            {"religion_protestantism", "religion", wxTRANSLATE("Protestantism")},
            {"religion_rel", "religion", wxTRANSLATE("Religious Studies")},
            {"religion_self", "religion", wxTRANSLATE("Self-Development")},
            {"russian_contemporary", "prose", wxTRANSLATE("Russian Contemporary Prose")},
            {"russian_fantasy", "sf", wxTRANSLATE("Slavic & Russian Fantasy")},
            {"sagas", "prose", wxTRANSLATE("Family Sagas")},
            {"samizdat", "other", wxTRANSLATE("Self-Published")},
            {"sci_abstract", "science", wxTRANSLATE("Abstracts & Theses")},
            {"sci_anachem", "science", wxTRANSLATE("Analytical Chemistry")},
            {"sci_biochem", "science", wxTRANSLATE("Biochemistry")},
            {"sci_biology", "science", wxTRANSLATE("Biology")},
            {"sci_biophys", "science", wxTRANSLATE("Biophysics")},
            {"sci_botany", "science", wxTRANSLATE("Botany")},
            {"sci_build", "science", wxTRANSLATE("Construction & Civil Engineering")},
            {"sci_business", "science", wxTRANSLATE("Business Studies")},
            {"sci_chem", "science", wxTRANSLATE("Chemistry")},
            {"sci_cosmos", "science", wxTRANSLATE("Astronomy & Space")},
            {"sci_culture", "science", wxTRANSLATE("Cultural Studies")},
            {"sci_ecology", "science", wxTRANSLATE("Ecology")},
            {"sci_economy", "science", wxTRANSLATE("Economics & Theory")},
            {"sci_geo", "science", wxTRANSLATE("Geology & Geography")},
            {"sci_history", "science", wxTRANSLATE("History")},
            {"sci_juris", "science", wxTRANSLATE("Law & Jurisprudence")},
            {"sci_linguistic", "science", wxTRANSLATE("Linguistics")},
            {"sci_math", "science", wxTRANSLATE("Mathematics")},
            {"sci_medicine", "science", wxTRANSLATE("Medicine")},
            {"sci_medicine_alternative", "science", wxTRANSLATE("Alternative Medicine")},
            {"sci_metal", "science", wxTRANSLATE("Metallurgy")},
            {"sci_orgchem", "science", wxTRANSLATE("Organic Chemistry")},
            {"sci_oriental", "science", wxTRANSLATE("Oriental Studies")},
            {"sci_pedagogy", "science", wxTRANSLATE("Pedagogy")},
            {"sci_philology", "science", wxTRANSLATE("Philology")},
            {"sci_philosophy", "science", wxTRANSLATE("Philosophy")},
            {"sci_phys", "science", wxTRANSLATE("Physics")},
            {"sci_physchem", "science", wxTRANSLATE("Physical Chemistry")},
            {"sci_politics", "science", wxTRANSLATE("Political Science")},
            {"sci_popular", "science", wxTRANSLATE("Popular Science")},
            {"sci_psychology", "science", wxTRANSLATE("Psychology")},
            {"sci_radio", "science", wxTRANSLATE("Radio Electronics")},
            {"sci_religion", "science", wxTRANSLATE("Religious History")},
            {"sci_social_studies", "science", wxTRANSLATE("Social Studies")},
            {"sci_state", "science", wxTRANSLATE("State & Law")},
            {"sci_tech", "science", wxTRANSLATE("Engineering & Technology")},
            {"sci_textbook", "science", wxTRANSLATE("Textbooks")},
            {"sci_theories", "science", wxTRANSLATE("Alternative Theories")},
            {"sci_transport", "science", wxTRANSLATE("Transport & Aviation")},
            {"sci_veterinary", "science", wxTRANSLATE("Veterinary Science")},
            {"sci_zoo", "science", wxTRANSLATE("Zoology")},
            {"science", "science", wxTRANSLATE("Science")},
            {"screenplays", "poetry", wxTRANSLATE("Screenplays")},
            {"sf", "sf", wxTRANSLATE("Science Fiction")},
            {"sf_action", "sf", wxTRANSLATE("Sci-Fi Action")},
            {"sf_cyberpunk", "sf", wxTRANSLATE("Cyberpunk")},
            {"sf_detective", "sf", wxTRANSLATE("Sci-Fi Detective")},
            {"sf_epic", "sf", wxTRANSLATE("Epic Fantasy")},
            {"sf_etc", "sf", wxTRANSLATE("Other Sci-Fi")},
            {"sf_fantasy", "sf", wxTRANSLATE("Fantasy")},
            {"sf_fantasy_city", "sf", wxTRANSLATE("Urban Fantasy")},
            {"sf_heroic", "sf", wxTRANSLATE("Heroic Fantasy")},
            {"sf_history", "sf", wxTRANSLATE("Alternate History")},
            {"sf_horror", "sf", wxTRANSLATE("Horror")},
            {"sf_humor", "sf", wxTRANSLATE("Humorous Sci-Fi")},
            {"sf_irony", "sf", wxTRANSLATE("Ironic Sci-Fi")},
            {"sf_litrpg", "sf", wxTRANSLATE("LitRPG")},
            {"sf_mystic", "sf", wxTRANSLATE("Mysticism")},
            {"sf_postapocalyptic", "sf", wxTRANSLATE("Post-Apocalyptic")},
            {"sf_realrpg", "sf", wxTRANSLATE("RealRPG")},
            {"sf_social", "sf", wxTRANSLATE("Social Sci-Fi")},
            {"sf_space", "sf", wxTRANSLATE("Space Opera")},
            {"sf_space_opera", "sf", wxTRANSLATE("Space Opera")},
            {"sf_stimpank", "sf", wxTRANSLATE("Steampunk")},
            {"sf_technofantasy", "sf", wxTRANSLATE("Technofantasy")},
            {"short_story", "prose", wxTRANSLATE("Short Stories")},
            {"song_poetry", "poetry", wxTRANSLATE("Song Lyrics")},
            {"story", "prose", wxTRANSLATE("Short Story")},
            {"tale_chivalry", "antique", wxTRANSLATE("Chivalric Romance")},
            {"theatre", "poetry", wxTRANSLATE("Theatre")},
            {"thriller", "detective", wxTRANSLATE("Thriller")},
            {"thriller_legal", "detective", wxTRANSLATE("Legal Thriller")},
            {"thriller_medical", "detective", wxTRANSLATE("Medical Thriller")},
            {"thriller_techno", "detective", wxTRANSLATE("Techno-Thriller")},
            {"tragedy", "poetry", wxTRANSLATE("Tragedy")},
            {"unfinished", "other", wxTRANSLATE("Unfinished")},
            {"unrecognised", "other", wxTRANSLATE("Uncategorized")},
            {"vaudeville", "poetry", wxTRANSLATE("Vaudeville")},
            {"visual_arts", "nonfiction", wxTRANSLATE("Visual Arts")},
        });

        constexpr bool genres_are_valid()
        {
            for (size_t i = 0; i < k_genres.size(); ++i)
            {
                if (i > 0 && !(k_genres[i - 1].code < k_genres[i].code))
                {
                    return false;
                }
                bool group_found = false;
                for (const auto& g : k_groups)
                {
                    if (g.id == k_genres[i].group_id)
                    {
                        group_found = true;
                        break;
                    }
                }
                if (!group_found)
                {
                    return false;
                }
            }
            return true;
        }

        static_assert(genres_are_valid(), "k_genres must be strictly sorted by lowercase code with valid group IDs");

        std::string_view trim_ascii(std::string_view s) noexcept
        {
            while (!s.empty() && static_cast<unsigned char>(s.front()) <= 0x20)
            {
                s.remove_prefix(1);
            }
            while (!s.empty() && static_cast<unsigned char>(s.back()) <= 0x20)
            {
                s.remove_suffix(1);
            }
            return s;
        }

        std::string to_lower_ascii(std::string_view s)
        {
            std::string out;
            out.reserve(s.size());
            for (unsigned char c : s)
            {
                if (c >= 'A' && c <= 'Z')
                {
                    c = static_cast<unsigned char>(c - 'A' + 'a');
                }
                out.push_back(static_cast<char>(c));
            }
            return out;
        }
    }

    std::span<const genre_group_entry> all_genre_groups() noexcept
    {
        return k_groups;
    }

    std::span<const genre_entry> all_genres() noexcept
    {
        return k_genres;
    }

    std::optional<genre_entry> lookup_genre(std::string_view code) noexcept
    {
        const std::string_view trimmed = trim_ascii(code);
        if (trimmed.empty() || trimmed.size() > 64)
        {
            return std::nullopt;
        }

        std::array<char, 64> lower_buf{};
        for (size_t i = 0; i < trimmed.size(); ++i)
        {
            unsigned char c = static_cast<unsigned char>(trimmed[i]);
            if (c >= 'A' && c <= 'Z')
            {
                c = static_cast<unsigned char>(c - 'A' + 'a');
            }
            lower_buf[i] = static_cast<char>(c);
        }
        const std::string_view key{lower_buf.data(), trimmed.size()};

        const auto it = std::ranges::lower_bound(k_genres, key, {}, &genre_entry::code);
        if (it != k_genres.end() && it->code == key)
        {
            return *it;
        }
        return std::nullopt;
    }

    std::string_view genre_group_for(std::string_view code) noexcept
    {
        if (const auto found = lookup_genre(code))
        {
            return found->group_id;
        }
        return "other";
    }

    std::optional<genre_group_entry> lookup_genre_group(std::string_view group_id) noexcept
    {
        const std::string_view trimmed = trim_ascii(group_id);
        for (const auto& g : k_groups)
        {
            if (g.id == trimmed)
            {
                return g;
            }
        }
        return std::nullopt;
    }

    wxString genre_display_label(std::string_view code)
    {
        if (const auto found = lookup_genre(code))
        {
            return wxGetTranslation(wxString::FromUTF8(found->label_msgid.data(), found->label_msgid.size()));
        }
        const std::string_view trimmed = trim_ascii(code);
        return from_utf8(trimmed.empty() ? code : trimmed);
    }

    wxString genre_group_label(std::string_view group_id)
    {
        if (const auto found = lookup_genre_group(group_id))
        {
            return wxGetTranslation(wxString::FromUTF8(found->label_msgid.data(), found->label_msgid.size()));
        }
        return from_utf8(group_id);
    }

    genre_label_map build_localized_genre_map()
    {
        genre_label_map map;
        map.reserve(k_genres.size() + k_groups.size());
        for (const auto& g : k_groups)
        {
            const wxString translated =
                wxGetTranslation(wxString::FromUTF8(g.label_msgid.data(), g.label_msgid.size()));
            map.emplace("@group:" + std::string{g.id}, litrealm::to_utf8(translated));
        }
        for (const auto& entry : k_genres)
        {
            const wxString translated =
                wxGetTranslation(wxString::FromUTF8(entry.label_msgid.data(), entry.label_msgid.size()));
            map.emplace(to_lower_ascii(entry.code), litrealm::to_utf8(translated));
        }
        return map;
    }
}
