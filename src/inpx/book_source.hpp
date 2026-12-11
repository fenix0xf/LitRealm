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

        const auto& rel = collection.source_archives[book.source];

        if (rel.empty() || rel.is_absolute() || rel.has_root_name() || rel.has_root_directory())
        {
            return std::unexpected{to_utf8(wxString::Format(_("book %u has an invalid source archive path"),
                                                            static_cast<unsigned>(book.unique_id)))};
        }

        for (const auto& part : rel)
        {
            if (part == "..")
            {
                return std::unexpected{to_utf8(wxString::Format(_("book %u has an invalid source archive path"),
                                                                static_cast<unsigned>(book.unique_id)))};
            }
        }

        return collection.inpx_path.parent_path() / rel;
    }

    inline std::expected<std::string, std::string> book_member_name(const book_item& book)
    {
        std::string member = book.file.name;

        if (member.empty())
        {
            return std::unexpected{to_utf8(wxString::Format(_("book %u has no file name"),
                                                            static_cast<unsigned>(book.unique_id)))};
        }

        std::string extension = book.file.ext;

        while (!extension.empty() && extension.front() == '.')
        {
            extension.erase(0, 1);
        }

        if (!extension.empty())
        {
            if (member.back() != '.')
            {
                member.push_back('.');
            }

            member.append(extension);
        }

        return member;
    }
}
