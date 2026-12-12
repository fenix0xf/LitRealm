#include "pch.hpp"

#include "test_framework.hpp"
#include "test_support.hpp"

#include "inpx/book_source.hpp"
#include "inpx/inpx_loader.hpp"

namespace
{
    tests::test_adder inpx_basic{"inpx.basic", []
    {
        const auto path = tests::write_temp_inpx("basic.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("1001", "Книга")) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->data.size() == 1, "exactly one book");
            tests::expect(collection->failed_items.empty(), "no failed items");

            const auto it = collection->data.find(1001);

            tests::expect(it != collection->data.end(), "book 1001 present");

            if (it != collection->data.end())
            {
                const auto& book = it->second;

                tests::expect(book.title == "Книга", "title");
                tests::expect(book.authors.size() == 1, "one author");

                if (book.authors.size() == 1)
                {
                    tests::expect(book.authors[0].last_name == "Иванов", "last name");
                    tests::expect(book.authors[0].first_name == "Иван", "first name");
                    tests::expect(book.authors[0].middle_name == "Иванович", "middle name");
                }

                tests::expect(book.genres.size() == 1 && book.genres[0] == "sf", "genre");
                tests::expect(book.keywords.size() == 2, "two keywords");
                tests::expect(book.file.name == "f1" && book.file.ext == "fb2" && book.file.size == 123, "file fields");
                tests::expect(book.series.name == "Серия" && book.series.num_in_series == 1, "series fields");
                tests::expect(book.lang == "ru", "lang");
                tests::expect(book.rate == 3, "rate");
                tests::expect(!book.is_deleted, "not deleted");
                tests::expect(book.date.get() == std::chrono::year_month_day{std::chrono::year{2008}, std::chrono::month{7}, std::chrono::day{5}},
                              "date");
            }
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_sources{"inpx.sources", []
    {
        const auto path = tests::write_temp_inpx("sources.inpx",
        {
            {"collection.info", "\xEF\xBB\xBF" "Test collection\nsecond line\n"},
            {"version.info", "20261101\r\n"},
            {"a.inp", tests::make_inp_line(tests::make_default_fields("3001", "First")) + "\n"},
            {"b.inp", tests::make_inp_line(tests::make_default_fields("3002", "Second")) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->data.size() == 2, "two books");
            tests::expect(collection->inpx_path == path, "inpx path is stored");
            tests::expect(collection->collection_name == "Test collection", "collection name from the first line");
            tests::expect(collection->version == "20261101", "version is trimmed");
            tests::expect(collection->source_archives.size() == 2, "one archive per inp");

            if (collection->source_archives.size() == 2)
            {
                tests::expect(collection->source_archives[0] == std::filesystem::path{"a.zip"}, "first archive name");
                tests::expect(collection->source_archives[1] == std::filesystem::path{"b.zip"}, "second archive name");
            }

            const auto first  = collection->data.find(3001);
            const auto second = collection->data.find(3002);

            tests::expect(first != collection->data.end(), "book 3001 present");
            tests::expect(second != collection->data.end(), "book 3002 present");

            if (first != collection->data.end())
            {
                tests::expect(first->second.source == 0, "book from a.inp has source 0");
            }

            if (second != collection->data.end())
            {
                tests::expect(second->second.source == 1, "book from b.inp has source 1");
            }
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_progress{"inpx.progress", []
    {
        const auto path = tests::write_temp_inpx("progress.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("3003", "Progress")) + "\n"},
        });

        litrealm::load_progress progress;
        litrealm::inpx_loader  loader;
        auto                   collection = loader.load(path, &progress);

        tests::expect(collection.has_value(), "load must succeed");
        tests::expect(progress.files_total.load() == 1, "one inp file is reported");
        tests::expect(progress.files_done.load() == 1, "one inp file is processed");
        tests::expect(progress.books.load() == 1, "one book is reported");

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_cancel{"inpx.cancel", []
    {
        const auto path = tests::write_temp_inpx("cancel.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("1008", "Cancelled")) + "\n"},
        });

        litrealm::load_progress progress;
        progress.cancel.store(true);

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path, &progress);

        tests::expect(!collection.has_value(), "a cancelled load must fail");
        tests::expect(!collection && collection.error() == litrealm::load_cancelled, "the load reports cancellation");
        tests::expect(progress.books.load() == 0, "no books are parsed after cancellation");
        tests::expect(progress.files_done.load() == 0, "no inp file is processed after cancellation");

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_trailing_field{"inpx.trailing_field", []
    {
        auto fields = tests::make_default_fields("1002", "Пятнадцать");
        fields.push_back(""); // 15th column, empty

        const auto path = tests::write_temp_inpx("trailing.inpx",
        {
            {"a.inp", tests::make_inp_line(fields) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->data.size() == 1, "one book despite trailing column");
            tests::expect(collection->failed_items.empty(), "no failed items");

            const auto it = collection->data.find(1002);

            tests::expect(it != collection->data.end(), "book 1002 present");

            if (it != collection->data.end())
            {
                tests::expect(it->second.title == "Пятнадцать", "title read from the fixed column");
                tests::expect(it->second.keywords.size() == 2, "keywords read from column 13");
            }
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_crlf{"inpx.crlf", []
    {
        const auto path = tests::write_temp_inpx("crlf.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("1003", "CRLF")) + "\r\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->data.size() == 1, "one book");
            tests::expect(collection->data.contains(1003), "book 1003 present");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_empty_title{"inpx.empty_title", []
    {
        std::string inp;
        inp += tests::make_inp_line(tests::make_default_fields("1004", "Good")) + "\n";
        inp += tests::make_inp_line(tests::make_default_fields("1014", "")) + "\n";

        const auto path = tests::write_temp_inpx("empty_title.inpx",
        {
            {"a.inp", inp},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->data.size() == 1, "only the valid book stored");
            tests::expect(collection->data.contains(1004), "valid book present");
            tests::expect(!collection->data.contains(1014), "empty-title book not stored");
            tests::expect(collection->failed_items.size() == 1, "empty title reported as failed item");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_invalid_libid{"inpx.invalid_libid", []
    {
        std::string inp;
        inp += tests::make_inp_line(tests::make_default_fields("1005", "Good")) + "\n";
        inp += tests::make_inp_line(tests::make_default_fields("not-a-number", "Bad id")) + "\n";

        const auto path = tests::write_temp_inpx("invalid_libid.inpx",
        {
            {"a.inp", inp},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->data.size() == 1, "only the valid book stored");
            tests::expect(collection->data.contains(1005), "valid book present");
            tests::expect(collection->failed_items.size() == 1, "invalid LIBID reported as failed item");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_all_invalid{"inpx.all_invalid", []
    {
        const auto path = tests::write_temp_inpx("all_invalid.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("1015", "")) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "a collection with no valid books still loads");
        tests::expect(collection->data.empty(), "no books stored");

        if (collection)
        {
            tests::expect(collection->failed_items.size() == 1, "the invalid line is reported as a failed item");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_structure_info{"inpx.structure_info", []
    {
        const std::string standard_structure =
            "AUTHOR;GENRE;TITLE;SERIES;SERNO;FILE;SIZE;LIBID;DEL;EXT;DATE;LANG;LIBRATE;KEYWORDS";

        const auto path = tests::write_temp_inpx("structure_info.inpx",
        {
            {"structure.info", standard_structure},
            {"a.inp", tests::make_inp_line(tests::make_default_fields("1016", "Structure")) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "archive with structure.info must load (no crash)");

        if (collection)
        {
            tests::expect(collection->data.contains(1016), "book parsed with declared structure");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_structure_custom{"inpx.structure_custom", []
    {
        // Declared schema differs from the default: TITLE is the first column, AUTHOR the second.
        const std::string custom_structure =
            "TITLE;AUTHOR;GENRE;SERIES;SERNO;FILE;SIZE;LIBID;DEL;EXT;DATE;LANG;LIBRATE;KEYWORDS";

        const std::vector<std::string> fields{
            "Книга по схеме",        // TITLE
            "Петров,Пётр,Петрович:", // AUTHOR
            "sf:",                   // GENRE
            "Серия",                 // SERIES
            "1",                     // SERNO
            "f1",                    // FILE
            "123",                   // SIZE
            "2001",                  // LIBID
            "0",                     // DEL
            "fb2",                   // EXT
            "2008-07-05",            // DATE
            "ru",                    // LANG
            "3",                     // LIBRATE
            "kw"                     // KEYWORDS
        };

        const auto path = tests::write_temp_inpx("structure_custom.inpx",
        {
            {"structure.info", custom_structure},
            {"a.inp", tests::make_inp_line(fields) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(2001);

            tests::expect(it != collection->data.end(), "book 2001 present");

            if (it != collection->data.end())
            {
                tests::expect(it->second.title == "Книга по схеме", "TITLE read from column 0 per declared structure");
                tests::expect(it->second.authors.size() == 1 && it->second.authors[0].last_name == "Петров",
                              "AUTHOR read from column 1 per declared structure");
            }
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_duplicate_within_file{"inpx.duplicate_within_file", []
    {
        std::string inp;
        inp += tests::make_inp_line(tests::make_default_fields("1005", "First")) + "\n";
        inp += tests::make_inp_line(tests::make_default_fields("1005", "Second")) + "\n";

        const auto path = tests::write_temp_inpx("duplicate_within.inpx",
        {
            {"a.inp", inp},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->data.size() == 1, "duplicate LIBID collapses to one book");
            tests::expect(collection->failed_items.size() == 1, "duplicate LIBID within file reported as failed item");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_duplicate_across_files{"inpx.duplicate_across_files", []
    {
        const auto path = tests::write_temp_inpx("duplicate_across.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("1006", "First")) + "\n"},
            {"b.inp", tests::make_inp_line(tests::make_default_fields("1006", "Second")) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->data.size() == 1, "duplicate LIBID across .inp collapses to one book");
            tests::expect(collection->failed_items.size() == 1, "cross-file duplicate is reported as a failed item");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_truncated_optional{"inpx.truncated_optional", []
    {
        auto fields = tests::make_default_fields("1007", "Short");
        fields.pop_back(); // drop the trailing KEYWORDS column

        const auto path = tests::write_temp_inpx("truncated_optional.inpx",
        {
            {"a.inp", tests::make_inp_line(fields) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->failed_items.empty(), "missing optional trailing column is not an error");
            tests::expect(collection->data.contains(1007), "book is stored");

            if (const auto it = collection->data.find(1007); it != collection->data.end())
            {
                tests::expect(it->second.title == "Short", "title");
                tests::expect(it->second.keywords.empty(), "missing keywords are empty");
            }
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_truncated_required{"inpx.truncated_required", []
    {
        // AUTHOR; GENRE; TITLE only: LIBID (required) is missing.
        const std::vector<std::string> fields{"Иванов,Иван,Иванович:", "sf:", "No libid"};

        const auto path = tests::write_temp_inpx("truncated_required.inpx",
        {
            {"a.inp", tests::make_inp_line(fields) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must not crash on a short line");

        if (collection)
        {
            tests::expect(collection->data.empty(), "line without LIBID is not stored");
            tests::expect(collection->failed_items.size() == 1, "line without LIBID is reported as a failed item");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_structure_empty{"inpx.structure_empty", []
    {
        const auto path = tests::write_temp_inpx("structure_empty.inpx",
        {
            {"structure.info", ""},
            {"a.inp", tests::make_inp_line(tests::make_default_fields("1017", "Empty structure")) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->data.contains(1017), "an empty structure.info falls back to the default structure");
            tests::expect(collection->failed_items.empty(), "no failed items");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_structure_bom{"inpx.structure_bom", []
    {
        const auto path = tests::write_temp_inpx("structure_bom.inpx",
        {
            {"structure.info", "\xEF\xBB\xBF"},
            {"a.inp", tests::make_inp_line(tests::make_default_fields("1023", "BOM structure")) + "\n"},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            tests::expect(collection->data.contains(1023), "a structure.info without AUTHOR falls back to the default structure");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_numeric_fields{"inpx.numeric_fields", []
    {
        // A LIBID with trailing garbage is not a number.
        {
            const auto path = tests::write_temp_inpx("numeric_libid.inpx",
            {
                {"a.inp", tests::make_inp_line(tests::make_default_fields("123abc", "Bad libid")) + "\n"},
            });

            litrealm::inpx_loader loader;
            auto                  collection = loader.load(path);

            tests::expect(collection.has_value(), "load must succeed");

            if (collection)
            {
                tests::expect(collection->data.empty(), "a partial LIBID is not accepted");
                tests::expect(collection->failed_items.size() == 1, "the line is reported as a failed item");
            }

            std::filesystem::remove(path);
        }

        // SIZE and SERNO accept only whole numbers; LIBRATE is limited to 0..5.
        {
            auto fields  = tests::make_default_fields("1018", "Numbers");
            fields[4]    = "28.6";   // SERNO
            fields[6]    = "123abc"; // SIZE
            fields[12]   = "6";      // LIBRATE

            const auto path = tests::write_temp_inpx("numeric_fields.inpx",
            {
                {"a.inp", tests::make_inp_line(fields) + "\n"},
            });

            litrealm::inpx_loader loader;
            auto                  collection = loader.load(path);

            tests::expect(collection.has_value(), "load must succeed");

            if (collection)
            {
                const auto it = collection->data.find(1018);

                tests::expect(it != collection->data.end(), "book 1018 present");

                if (it != collection->data.end())
                {
                    tests::expect(it->second.series.num_in_series == 0, "a partial series number is not accepted");
                    tests::expect(it->second.file.size == 0, "a partial size is not accepted");
                    tests::expect(it->second.rate == -1, "a rate above 5 is rejected");
                }
            }

            std::filesystem::remove(path);
        }

        // A rate above INT32_MAX must not wrap into a valid value.
        {
            auto fields = tests::make_default_fields("1019", "Wrapped rate");
            fields[12]  = "4294967295";

            const auto path = tests::write_temp_inpx("numeric_rate.inpx",
            {
                {"a.inp", tests::make_inp_line(fields) + "\n"},
            });

            litrealm::inpx_loader loader;
            auto                  collection = loader.load(path);

            tests::expect(collection.has_value(), "load must succeed");

            if (collection)
            {
                const auto it = collection->data.find(1019);

                tests::expect(it != collection->data.end(), "book 1019 present");
                tests::expect(it != collection->data.end() && it->second.rate == -1, "a huge rate is invalid, not wrapped");
            }

            std::filesystem::remove(path);
        }

        // Whole numbers are still accepted.
        {
            auto fields = tests::make_default_fields("1022", "Valid numbers");
            fields[4]   = "2";
            fields[6]   = "42";
            fields[12]  = "5";

            const auto path = tests::write_temp_inpx("numeric_valid.inpx",
            {
                {"a.inp", tests::make_inp_line(fields) + "\n"},
            });

            litrealm::inpx_loader loader;
            auto                  collection = loader.load(path);

            tests::expect(collection.has_value(), "load must succeed");

            if (collection)
            {
                const auto it = collection->data.find(1022);

                tests::expect(it != collection->data.end(), "book 1022 present");

                if (it != collection->data.end())
                {
                    tests::expect(it->second.series.num_in_series == 2, "a whole series number is accepted");
                    tests::expect(it->second.file.size == 42, "a whole size is accepted");
                    tests::expect(it->second.rate == 5, "rate 5 is accepted");
                }
            }

            std::filesystem::remove(path);
        }
    }};

    // Flips one byte of a member's data, so reading that member fails its CRC check.
    void corrupt_member_data(const std::filesystem::path& archive_path, const std::string_view member)
    {
        mzip::zip_file zip;
        const auto     loaded = zip.load(archive_path);
        tests::expect(loaded.has_value(), "reload the archive for corruption");

        if (!loaded)
        {
            return;
        }

        const auto info = zip.getinfo(member);
        tests::expect(info.has_value(), "member info for corruption");

        if (!info)
        {
            return;
        }

        std::fstream stream{archive_path, std::ios::in | std::ios::out | std::ios::binary};
        tests::expect(stream.is_open(), "open the archive for corruption");

        if (!stream.is_open())
        {
            return;
        }

        std::array<unsigned char, 30> header{};
        stream.seekg(static_cast<std::streamoff>(info->header_offset));
        stream.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));

        const auto name_len    = static_cast<std::streamoff>(header[26] | (header[27] << 8));
        const auto extra_len   = static_cast<std::streamoff>(header[28] | (header[29] << 8));
        const auto data_offset = static_cast<std::streamoff>(info->header_offset) + 30 + name_len + extra_len;

        char byte{};
        stream.seekg(data_offset);
        stream.read(&byte, 1);
        byte ^= static_cast<char>(0xFF);
        stream.seekp(data_offset);
        stream.write(&byte, 1);
        stream.close();
    }

    tests::test_adder inpx_partial_worker_failure{"inpx.partial_worker_failure", []
    {
        if (std::thread::hardware_concurrency() < 2)
        {
            tests::skip("needs at least two load workers");
            return;
        }

        const auto path = tests::write_temp_inpx("partial_worker.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("1020", "Survivor")) + "\n"},
            {"b.inp", tests::make_inp_line(tests::make_default_fields("1021", "Corrupted")) + "\n"},
        });

        corrupt_member_data(path, "b.inp");

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "a partial load still succeeds");

        if (collection)
        {
            tests::expect(collection->data.contains(1020), "the intact file is loaded");
            tests::expect(!collection->failed_items.empty(), "the failed worker is reported in failed_items");
        }

        std::filesystem::remove(path);
    }};

    tests::test_adder inpx_structure_bom_and_traversal{"inpx.structure_bom_and_traversal", []
    {
        // Custom structure.info with UTF-8 BOM and a second line, plus uppercase .INP member.
        const std::string line = tests::make_inp_line({"Custom Title", "Иванов,Иван,Иванович", "9001"}) + "\n";
        const auto        path = tests::write_temp_inpx("bom_custom_upper.inpx",
        {
            {"structure.info", "\xEF\xBB\xBF" "TITLE;AUTHOR;LIBID\nignored second line\n"},
            {"UPPER.INP", line},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load with BOM custom structure and uppercase .INP must succeed");

        if (collection)
        {
            const auto it = collection->data.find(9001);
            tests::expect(it != collection->data.end() && it->second.title == "Custom Title",
                          "custom structure with BOM parses TITLE and LIBID");
        }

        std::filesystem::remove(path);

        // Path traversal in .inp entry names cannot escape inpx_path.parent_path().
        const auto trav_path = tests::write_temp_inpx("traversal.inpx",
        {
            {"../outside.inp", tests::make_inp_line(tests::make_default_fields("9002", "Outside")) + "\n"},
        });

        auto trav = loader.load(trav_path);
        tests::expect(trav.has_value(), "traversal archive loads metadata");

        if (trav)
        {
            if (const auto it = trav->data.find(9002); it != trav->data.end())
            {
                tests::expect(!litrealm::book_archive_path(*trav, it->second).has_value(),
                              "parent traversal source archive path is rejected");
            }

            // Absolute source archive path is also rejected by book_archive_path().
            trav->source_archives.emplace_back("/tmp/abs.zip");
            litrealm::book_item abs_book;
            abs_book.unique_id = 9003;
            abs_book.source    = static_cast<uint32_t>(trav->source_archives.size() - 1);
            tests::expect(!litrealm::book_archive_path(*trav, abs_book).has_value(),
                          "absolute source archive path is rejected");
        }

        std::filesystem::remove(trav_path);
    }};

    tests::test_adder inpx_folder_column{"inpx.folder_column", []
    {
        const std::string structure = "AUTHOR;TITLE;LIBID;FOLDER\n";
        const std::string line_a =
            tests::make_inp_line({"Иванов,Иван,", "Book A", "9101", "books.v2"}) + "\n"
            + tests::make_inp_line({"Иванов,Иван,", "Book B", "9102", "sub\\pack.zip"}) + "\n"
            + tests::make_inp_line({"Иванов,Иван,", "Book C", "9103", ""}) + "\n"
            + tests::make_inp_line({"Иванов,Иван,", "Book D", "9104", "../escape.zip"}) + "\n";
        const std::string line_b =
            tests::make_inp_line({"Петров,Пётр,", "Book E", "9105", "books.v2"}) + "\n";

        const auto path = tests::write_temp_inpx("folder_col.inpx",
        {
            {"structure.info", structure},
            {"a.inp", line_a},
            {"b.inp", line_b},
        });

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(path);

        tests::expect(collection.has_value(), "load with FOLDER column must succeed");

        if (collection)
        {
            const auto check = [&](uint32_t id, const std::filesystem::path& expected_rel)
            {
                const auto it = collection->data.find(id);
                tests::expect(it != collection->data.end(), std::format("book {} present", id));
                if (it != collection->data.end())
                {
                    const auto arch = litrealm::book_archive_path(*collection, it->second);
                    tests::expect(arch.has_value() && *arch == collection->inpx_path.parent_path() / expected_rel,
                                  std::format("book {} archive matches {}", id, expected_rel.string()));
                }
            };

            check(9101, "books.v2.zip");
            check(9102, std::filesystem::path{"sub"} / "pack.zip");
            check(9103, "a.zip");
            check(9105, "books.v2.zip");

            if (const auto it = collection->data.find(9104); it != collection->data.end())
            {
                tests::expect(!litrealm::book_archive_path(*collection, it->second).has_value(),
                              "traversal FOLDER is rejected instead of falling back to .inp");
            }
        }

        std::filesystem::remove(path);
    }};
}
