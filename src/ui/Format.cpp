#include "pch.hpp"

#include "ui/Format.hpp"

#include <wx/numformatter.h>

namespace ui
{
    wxString from_utf8(const std::string_view text)
    {
        if (text.empty())
        {
            return {};
        }

        return wxString::FromUTF8(text.data(), text.size());
    }

    std::filesystem::path to_fs_path(const wxString& text)
    {
#ifdef _WIN32
        return std::filesystem::path{text.ToStdWstring()};
#else
        return std::filesystem::path{text.ToStdString(wxConvUTF8)};
#endif
    }

    wxString to_wx_string(const std::filesystem::path& path)
    {
#ifdef _WIN32
        return wxString{path.wstring()};
#else
        return wxString::FromUTF8(path.string().c_str());
#endif
    }

    wxString format_authors(const litrealm::book_item& book, const bool short_form)
    {
        if (book.authors.empty())
        {
            return _("Unknown author");
        }

        if (short_form)
        {
            wxString result = from_utf8(book.authors.front().full_name());
            result.Trim();

            if (book.authors.size() > 1)
            {
                result += wxString::Format(" +%u", static_cast<unsigned>(book.authors.size() - 1));
            }

            return result;
        }

        wxString result;

        for (const auto& author : book.authors)
        {
            if (!result.empty())
            {
                result += ", ";
            }

            wxString name = from_utf8(author.full_name());
            name.Trim();
            result += name;
        }

        return result;
    }

    wxString format_series(const litrealm::book_item& book)
    {
        if (book.series.name.empty())
        {
            return {};
        }

        wxString result = from_utf8(book.series.name);

        if (book.series.num_in_series > 0)
        {
            result += wxString::Format(" #%u", book.series.num_in_series);
        }

        return result;
    }

    wxString format_date(const litrealm::book_item& book)
    {
        if (!book.date.is_valid())
        {
            return {};
        }

        const auto date = book.date.get();

        return wxString::Format("%04d-%02d-%02d",
                                static_cast<int>(date.year()),
                                static_cast<int>(static_cast<unsigned>(date.month())),
                                static_cast<int>(static_cast<unsigned>(date.day())));
    }

    wxString format_year(const litrealm::book_item& book)
    {
        if (!book.date.is_valid())
        {
            return {};
        }

        return wxString::Format("%d", static_cast<int>(book.date.get().year()));
    }

    wxString format_size(const uint32_t bytes)
    {
        if (bytes < 1024)
        {
            // TRANSLATORS: %u is the file size; keep the unit short.
            return wxString::Format(_("%u B"), bytes);
        }

        if (bytes < 1024 * 1024)
        {
            // TRANSLATORS: %.1f is the file size; keep the unit short.
            return wxString::Format(_("%.1f KB"), static_cast<double>(bytes) / 1024.0);
        }

        // TRANSLATORS: %.1f is the file size; keep the unit short.
        return wxString::Format(_("%.1f MB"), static_cast<double>(bytes) / (1024.0 * 1024.0));
    }

    wxString format_count(const size_t value)
    {
        return wxNumberFormatter::ToString(static_cast<long>(value));
    }

    wxString html_escape(const wxString& text)
    {
        wxString result = text;
        result.Replace("&", "&amp;");
        result.Replace("<", "&lt;");
        result.Replace(">", "&gt;");
        result.Replace("\"", "&quot;");
        result.Replace("'", "&#39;");
        return result;
    }
}
