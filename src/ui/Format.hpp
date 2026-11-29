#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace ui
{
    wxString from_utf8(std::string_view text);

    // wxWidgets strings are UTF-16 on Windows and UTF-8 elsewhere; these keep the conversion in one place.
    std::filesystem::path to_fs_path(const wxString& text);
    wxString              to_wx_string(const std::filesystem::path& path);
    wxString format_authors(const litrealm::book_item& book, bool short_form);
    wxString format_series(const litrealm::book_item& book);
    wxString format_date(const litrealm::book_item& book);
    wxString format_year(const litrealm::book_item& book);
    wxString format_size(uint32_t bytes);
    wxString format_count(size_t value);
    wxString html_escape(const wxString& text);
}
