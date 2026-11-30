#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace litrealm
{
    inline std::expected<std::filesystem::path, std::string> book_archive_path(const book_collection& collection,
                                                                               const book_item&       book)
    {
        if (book.source >= collection.source_archives.size())
        {
            return std::unexpected{to_utf8(wxString::Format(_("book %u has no source archive"),
                                                            static_cast<unsigned>(book.unique_id)))};
        }

        return collection.inpx_path.parent_path() / collection.source_archives[book.source];
    }

    inline std::expected<std::string, std::string> book_member_name(const book_item& book)
    {
        std::string member    = book.file.name;
        std::string extension = book.file.ext;

        while (!extension.empty() && extension.front() == '.')
        {
            extension.erase(0, 1);
        }

        if (!extension.empty())
        {
            if (!member.empty() && member.back() != '.')
            {
                member.push_back('.');
            }

            member.append(extension);
        }

        if (member.empty())
        {
            return std::unexpected{to_utf8(wxString::Format(_("book %u has no file name"),
                                                            static_cast<unsigned>(book.unique_id)))};
        }

        return member;
    }
}
