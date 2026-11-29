#pragma once

#include "pch.hpp"

#include "test_framework.hpp"

namespace tests
{
    // The real-library tests read the local INPX collection; point LITREALM_REAL_INPX at a
    // local copy to use another path.
    inline std::filesystem::path real_inpx_path()
    {
        if (const char* configured = std::getenv("LITREALM_REAL_INPX"); configured && *configured)
        {
            return std::filesystem::path{configured};
        }

#ifdef _WIN32
        return std::filesystem::path{R"(C:\books\library\library.inpx)"};
#else
        return std::filesystem::path{"/home/user/books/library/library.inpx"};
#endif
    }

    inline constexpr char inpx_field_delimiter = '\004';

    inline std::string make_inp_line(const std::vector<std::string>& fields)
    {
        std::string line;

        for (size_t i = 0; i < fields.size(); i++)
        {
            if (i != 0)
            {
                line.push_back(inpx_field_delimiter);
            }

            line.append(fields[i]);
        }

        return line;
    }

    inline std::filesystem::path write_temp_inpx(const std::string&                                     file_name,
                                                 const std::vector<std::pair<std::string, std::string>>& entries)
    {
        const auto dir = std::filesystem::temp_directory_path() / "litrealm_tests";

        std::error_code ec;
        std::filesystem::create_directories(dir, ec);

        const auto path = dir / file_name;

        mzip::zip_file archive;

        for (const auto& [archive_name, data] : entries)
        {
            const auto write_result = archive.writestr(archive_name, data);
            expect(write_result.has_value(),
                   "writestr failed: " + archive_name + ": " + (write_result ? std::string{} : write_result.error().estring));
        }

        const auto save_result = archive.save(path);
        expect(save_result.has_value(), "save failed: " + path.string() + ": " + (save_result ? std::string{} : save_result.error().estring));

        return path;
    }

    inline std::vector<std::string> make_default_fields(std::string_view libid, std::string_view title)
    {
        return std::vector<std::string>{
            "Иванов,Иван,Иванович:", // AUTHOR
            "sf:",                   // GENRE
            std::string{title},      // TITLE
            "Серия",                 // SERIES
            "1",                     // SERNO
            "f1",                    // FILE
            "123",                   // SIZE
            std::string{libid},      // LIBID
            "0",                     // DEL
            "fb2",                   // EXT
            "2008-07-05",            // DATE
            "ru",                    // LANG
            "3",                     // LIBRATE
            "ключ1:ключ2"            // KEYWORDS
        };
    }
}
