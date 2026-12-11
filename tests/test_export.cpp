#include "pch.hpp"

#include <iterator>

#include "test_framework.hpp"
#include "test_support.hpp"

#include "books_export.hpp"
#include "inpx/book_source.hpp"
#include "inpx/inpx_loader.hpp"

namespace
{
    std::filesystem::path make_output_dir(std::string_view name)
    {
        std::error_code ec;
        const auto      dir = std::filesystem::temp_directory_path() / "litrealm_tests" / name;

        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        tests::expect(!ec, std::format("create output dir: {}", ec.message()));

        return dir;
    }

    std::filesystem::path create_archive(const std::filesystem::path& inpx_path,
                                         std::string_view             inp_name,
                                         std::string_view             member,
                                         std::string_view             content)
    {
        auto zip_path = inpx_path.parent_path() / std::filesystem::path{inp_name}.replace_extension(".zip");

        mzip::zip_file zip;
        const auto     written = zip.writestr(member, content);
        tests::expect(written.has_value(), std::format("write archive member: {}", written ? "" : written.error().estring));

        const auto saved = zip.save(zip_path);
        tests::expect(saved.has_value(), std::format("save archive: {}", saved ? "" : saved.error().estring));

        return zip_path;
    }

    std::string read_file(const std::filesystem::path& path)
    {
        std::ifstream stream{path, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{}};
    }

    tests::test_adder export_default_name{"export.default_name", []
    {
        const auto inpx_path = tests::write_temp_inpx("export_default.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("4001", "Книга")) + "\n"},
        });

        const auto zip_path = create_archive(inpx_path, "a.inp", "f1.fb2", "<FictionBook>hello</FictionBook>");

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(inpx_path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(4001);
            tests::expect(it != collection->data.end(), "book 4001 present");

            if (it != collection->data.end())
            {
                const auto output_dir = make_output_dir("export_default");
                const auto name       = litrealm::make_export_filename(it->second);

                tests::expect(name.has_value(), "default file name must be generated");
                tests::expect(name && *name == "Иванов Иван Иванович-Книга-4001.fb2", "default file name");

                const auto exported = litrealm::export_book(*collection, it->second, output_dir);

                tests::expect(exported.has_value(), "export must succeed");

                if (exported)
                {
                    tests::expect(exported->filename() == std::filesystem::path{*name}, "exported file name");
                    tests::expect(read_file(*exported) == "<FictionBook>hello</FictionBook>", "exported content");

                    const auto again = litrealm::export_book(*collection, it->second, output_dir);

                    tests::expect(again.has_value(), "repeated export must overwrite the same file");

                    if (again)
                    {
                        tests::expect(again->filename() == exported->filename(), "repeated export keeps the same name");
                    }
                }

                std::filesystem::remove_all(output_dir);
            }
        }

        std::filesystem::remove(zip_path);
        std::filesystem::remove(inpx_path);
    }};

    tests::test_adder export_target_is_directory{"export.target_is_directory", []
    {
        const auto inpx_path = tests::write_temp_inpx("export_dir_target.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("4010", "Каталог")) + "\n"},
        });

        const auto zip_path = create_archive(inpx_path, "a.inp", "f1.fb2", "<FictionBook>directory</FictionBook>");

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(inpx_path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(4010);

            tests::expect(it != collection->data.end(), "book 4010 present");

            if (it != collection->data.end())
            {
                const auto output_dir = make_output_dir("export_target_is_directory");
                const auto name       = litrealm::make_export_filename(it->second);

                tests::expect(name.has_value(), "file name must be generated");

                if (name)
                {
                    const auto      target = output_dir / *name;
                    const auto      inner  = target / "keep.txt";
                    std::error_code ec;

                    std::filesystem::create_directories(target, ec);
                    tests::expect(!ec, std::format("create target directory: {}", ec.message()));

                    // An empty directory is the case where the old code removed it and reported success.
                    auto exported = litrealm::export_book(*collection, it->second, output_dir);

                    tests::expect(!exported.has_value(), "export on top of an empty directory must fail");
                    tests::expect(std::filesystem::is_directory(target, ec), "the empty directory stays in place");

                    if (std::ofstream out{inner, std::ios::binary})
                    {
                        out << "keep";
                    }

                    exported = litrealm::export_book(*collection, it->second, output_dir);

                    tests::expect(!exported.has_value(), "export on top of a non-empty directory must fail");
                    tests::expect(std::filesystem::is_directory(target, ec), "the non-empty directory stays in place");
                    tests::expect(std::filesystem::exists(inner, ec), "the directory content is kept");
                    tests::expect(!std::filesystem::exists(std::filesystem::path{target}.concat(".part"), ec),
                                  "the temporary file is removed");
                }

                std::filesystem::remove_all(output_dir);
            }
        }

        std::filesystem::remove(zip_path);
        std::filesystem::remove(inpx_path);
    }};

    tests::test_adder export_temp_is_exclusive{"export.temporary_file_is_exclusive", []
    {
        const auto inpx_path = tests::write_temp_inpx("export_temp.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("4011", "Временный")) + "\n"},
        });

        const auto zip_path = create_archive(inpx_path, "a.inp", "f1.fb2", "<FictionBook>temp</FictionBook>");

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(inpx_path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(4011);

            tests::expect(it != collection->data.end(), "book 4011 present");

            if (it != collection->data.end())
            {
                const auto output_dir = make_output_dir("export_temp_is_exclusive");
                const auto name       = litrealm::make_export_filename(it->second);

                tests::expect(name.has_value(), "file name must be generated");

                if (name)
                {
                    const auto      target = output_dir / *name;
                    auto            temp   = target;
                    std::error_code ec;

                    temp += ".part";

                    {
                        std::ofstream out{temp, std::ios::binary};
                        out << "keep";
                    }

                    auto exported = litrealm::export_book(*collection, it->second, output_dir);

                    tests::expect(!exported.has_value(), "export must fail when the temporary file already exists");
                    tests::expect(!exported && exported.error().find(".part") != std::string::npos,
                                  "the error names the temporary file");
                    tests::expect(read_file(temp) == "keep", "the existing temporary file is left untouched");
                    tests::expect(!std::filesystem::exists(target, ec), "nothing is written over the target");

#ifdef _WIN32
                    std::filesystem::remove(temp, ec);
                    tests::note("symlink and hard link cases are skipped on Windows");
#else
                    // A symlinked temporary file used to truncate the file it points to.
                    {
                        std::ofstream out{target, std::ios::binary};
                        out << "old";
                    }

                    std::filesystem::remove(temp, ec);
                    std::filesystem::create_symlink(target, temp, ec);
                    tests::expect(!ec, std::format("create temporary symlink: {}", ec.message()));

                    exported = litrealm::export_book(*collection, it->second, output_dir);

                    tests::expect(!exported.has_value(), "export must fail when the temporary file is a symlink");
                    tests::expect(read_file(target) == "old", "the file behind the symlink is not truncated");
                    tests::expect(std::filesystem::is_symlink(temp, ec), "the symlink is left in place");

                    std::filesystem::remove(temp, ec);
                    std::filesystem::create_hard_link(target, temp, ec);
                    tests::expect(!ec, std::format("create temporary hard link: {}", ec.message()));

                    exported = litrealm::export_book(*collection, it->second, output_dir);

                    tests::expect(!exported.has_value(), "export must fail when the temporary file is a hard link");
                    tests::expect(read_file(target) == "old", "the file behind the hard link is not truncated");

                    std::filesystem::remove(temp, ec);
                    std::filesystem::create_symlink(std::filesystem::path{target}.concat(".missing"), temp, ec);
                    tests::expect(!ec, std::format("create dangling symlink: {}", ec.message()));

                    exported = litrealm::export_book(*collection, it->second, output_dir);

                    tests::expect(!exported.has_value(), "export must fail when the temporary file is a dangling symlink");
                    tests::expect(std::filesystem::is_symlink(temp, ec), "the dangling symlink is left in place");
#endif

                    std::filesystem::remove_all(output_dir);
                }
            }
        }

        std::filesystem::remove(zip_path);
        std::filesystem::remove(inpx_path);
    }};

    tests::test_adder export_template_variables{"export.template_variables", []
    {
        litrealm::book_item book;

        book.unique_id = 4002;
        book.authors.emplace_back("Иванов,Иван,Иванович", ',');
        book.genres.emplace_back("sf");
        book.title              = "Книга";
        book.series.name        = "Серия";
        book.series.num_in_series = 1;
        book.file.name          = "f1";
        book.file.ext           = "fb2";
        book.date               = litrealm::book_date{"2008-07-05"};
        book.lang               = "ru";

        const auto name = litrealm::make_export_filename(
            book,
            "{authors}-{series}-{serno}-{year}-{lang}-{genre}-{libid}");

        tests::expect(name.has_value(), "template with all variables must generate a name");
        tests::expect(name && *name == "Иванов Иван Иванович-Серия-1-2008-ru-sf-4002.fb2", "all variables expand");

        const auto default_name = litrealm::make_export_filename(book, "");

        tests::expect(default_name.has_value(), "empty template falls back to the default");
        tests::expect(default_name && *default_name == "Иванов Иван Иванович-Книга-4002.fb2", "empty template uses default");

        const auto empty_series = litrealm::make_export_filename(book, "{series_name}");

        tests::expect(!empty_series.has_value(), "unknown variable is rejected");

        const auto unclosed = litrealm::validate_filename_template("{author");

        tests::expect(!unclosed.has_value(), "unclosed variable is rejected");

        const auto unexpected = litrealm::validate_filename_template("author}");

        tests::expect(!unexpected.has_value(), "unexpected closing brace is rejected");

        const auto empty = litrealm::validate_filename_template("");

        tests::expect(!empty.has_value(), "empty template is rejected by validation");

        const auto valid = litrealm::validate_filename_template(litrealm::default_filename_template);

        tests::expect(valid.has_value(), "default template is valid");
        tests::expect(litrealm::filename_variables().size() == 9, "nine template variables are exposed");

        book.series.name.clear();
        book.series.num_in_series = 0;

        const auto fallback = litrealm::make_export_filename(book, "{series}");

        tests::expect(fallback.has_value(), "empty variable result falls back to the default template");
        tests::expect(fallback && *fallback == "Иванов Иван Иванович-Книга-4002.fb2", "fallback name");
    }};

    tests::test_adder export_sanitize{"export.sanitize", []
    {
        litrealm::book_item book;

        book.unique_id = 4003;
        book.authors.emplace_back("Иванов,Иван,Иванович", ',');
        book.title = "a/b:c*?\"<>|";
        book.file.ext = "fb2";

        const auto sanitized = litrealm::make_export_filename(book, "{title}");

        tests::expect(sanitized.has_value(), "forbidden characters must not fail the name");
        tests::expect(sanitized && sanitized->find_first_of("<>:\"/\\|?*") == std::string::npos, "forbidden characters are removed");

        book.title = "CON";

        const auto reserved = litrealm::make_export_filename(book, "{title}");

        tests::expect(reserved.has_value() && *reserved == "_CON.fb2", "reserved Windows name is prefixed");

        book.title = "book.";

        const auto trailing = litrealm::make_export_filename(book, "{title}");

        tests::expect(trailing.has_value() && *trailing == "book.fb2", "trailing dot is removed");

        // Windows reserved name with trailing space before dot.
        book.title = "CON .foo";
        const auto reserved_space = litrealm::make_export_filename(book, "{title}");
        tests::expect(reserved_space.has_value() && *reserved_space == "_CON .foo.fb2",
                      "reserved Windows name with space before dot is prefixed");

        // Trailing dots and overly long extension.
        book.title    = "book";
        book.file.ext = "fb2...";
        const auto trailing_ext = litrealm::make_export_filename(book, "{title}");
        tests::expect(trailing_ext.has_value() && *trailing_ext == "book.fb2", "trailing dots in extension are stripped");

        book.file.ext = std::string(64, 'a');
        const auto long_ext = litrealm::make_export_filename(book, "{title}");
        tests::expect(long_ext.has_value() && *long_ext == "book.fb2", "overly long extension falls back to fb2");

        // Invalid UTF-8 byte in title does not truncate the rest of the filename.
        book.file.ext = "fb2";
        book.title    = "Привет\xFFМир";
        const auto bad_utf8 = litrealm::make_export_filename(book, "{title}-{libid}");
        tests::expect(bad_utf8.has_value() && *bad_utf8 == "Привет_Мир-4003.fb2",
                      "invalid UTF-8 byte is sanitized without truncating");

        // Author without middle name has no trailing space in export filename.
        book.authors.clear();
        book.authors.emplace_back("Tolkien,John,", ',');
        book.title = "Hobbit";
        const auto western = litrealm::make_export_filename(book, "{author}-{title}");
        tests::expect(western.has_value() && *western == "Tolkien John-Hobbit.fb2",
                      "author without middle name has no trailing space");

        // Empty file.name with non-empty file.ext is rejected by book_member_name().
        book.file.name.clear();
        book.file.ext = "fb2";
        const auto empty_member = litrealm::book_member_name(book);
        tests::expect(!empty_member.has_value(), "empty file.name is rejected even when ext is non-empty");
    }};

    tests::test_adder export_fb2_zip{"export.fb2_zip", []
    {
        auto fields      = tests::make_default_fields("4004", "Zipped");
        fields[9]        = "fb2.zip"; // EXT

        const auto inpx_path = tests::write_temp_inpx("export_fb2zip.inpx",
        {
            {"a.inp", tests::make_inp_line(fields) + "\n"},
        });

        const auto zip_path = create_archive(inpx_path, "a.inp", "f1.fb2.zip", "PK\x03\x04" "content");

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(inpx_path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(4004);
            tests::expect(it != collection->data.end(), "book 4004 present");

            if (it != collection->data.end())
            {
                const auto output_dir = make_output_dir("export_fb2zip");
                const auto name       = litrealm::make_export_filename(it->second);

                tests::expect(name.has_value(), "fb2.zip name must be generated");
                tests::expect(name && name->ends_with(".fb2.zip"), "fb2.zip extension is preserved");

                const auto exported = litrealm::export_book(*collection, it->second, output_dir);

                tests::expect(exported.has_value(), "fb2.zip export must succeed");
                tests::expect(exported && read_file(*exported) == "PK\x03\x04" "content", "fb2.zip content");

                std::filesystem::remove_all(output_dir);
            }
        }

        std::filesystem::remove(zip_path);
        std::filesystem::remove(inpx_path);
    }};

    tests::test_adder export_errors{"export.errors", []
    {
        const auto inpx_path = tests::write_temp_inpx("export_errors.inpx",
        {
            {"a.inp", tests::make_inp_line(tests::make_default_fields("4005", "Errors")) + "\n"},
        });

        auto zip_path = create_archive(inpx_path, "a.inp", "f1.fb2", "<FictionBook/>");

        litrealm::inpx_loader loader;
        auto                  collection = loader.load(inpx_path);

        tests::expect(collection.has_value(), "load must succeed");

        if (collection)
        {
            const auto it = collection->data.find(4005);
            tests::expect(it != collection->data.end(), "book 4005 present");

            if (it != collection->data.end())
            {
                const auto output_dir = make_output_dir("export_errors");

                std::filesystem::remove(zip_path);

                const auto missing_archive = litrealm::export_book(*collection, it->second, output_dir);

                tests::expect(!missing_archive.has_value(), "missing archive is reported");

                zip_path = create_archive(inpx_path, "a.inp", "other.fb2", "x");

                const auto missing_member = litrealm::export_book(*collection, it->second, output_dir);

                tests::expect(!missing_member.has_value(), "missing archive member is reported");

                std::filesystem::remove_all(output_dir);

                const auto missing_output = litrealm::export_book(*collection, it->second, output_dir);

                tests::expect(!missing_output.has_value(), "missing output directory is reported");

                const auto invalid_template =
                    litrealm::export_book(*collection, it->second, make_output_dir("export_errors_template"), "{bogus}");

                tests::expect(!invalid_template.has_value(), "invalid template is reported");

                std::filesystem::remove_all(std::filesystem::temp_directory_path() / "litrealm_tests" / "export_errors_template");
            }
        }

        std::filesystem::remove(zip_path);
        std::filesystem::remove(inpx_path);
    }};
}
