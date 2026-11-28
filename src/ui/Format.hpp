#pragma once

#include "pch.hpp"

#include "books_common.hpp"

namespace ui
{
    wxString from_utf8(std::string_view text);
    wxString format_authors(const litrealm::book_item& book, bool short_form);
    wxString format_series(const litrealm::book_item& book);
    wxString format_date(const litrealm::book_item& book);
    wxString format_year(const litrealm::book_item& book);
    wxString format_size(uint32_t bytes);
    wxString format_count(size_t value);
    wxString html_escape(const wxString& text);
}
