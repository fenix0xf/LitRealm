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

        wxString result = wxString::FromUTF8(text.data(), text.size());

        if (!result.empty())
        {
            return result;
        }

        // Lossy fallback: replace invalid UTF-8 bytes with U+FFFD so malformed metadata still renders.
        std::string sanitized;
        sanitized.reserve(text.size() + 8);

        auto       u8data = reinterpret_cast<const utf8proc_uint8_t*>(text.data());
        const auto size   = static_cast<utf8proc_ssize_t>(text.size());

        for (utf8proc_ssize_t pos = 0; pos < size;)
        {
            utf8proc_int32_t codepoint{-1};
            const auto       step = utf8proc_iterate(u8data + pos, size - pos, &codepoint);

            if (step <= 0 || codepoint < 0)
            {
                sanitized.append("\xEF\xBF\xBD");
                ++pos;
                continue;
            }

            sanitized.append(text.data() + pos, static_cast<size_t>(step));
            pos += step;
        }

        return wxString::FromUTF8(sanitized.data(), sanitized.size());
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
        return wxNumberFormatter::ToString(static_cast<wxLongLong_t>(value));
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

    std::vector<std::string> split_keywords(const std::span<const std::string> raw_keywords)
    {
        std::vector<std::string> out;
        for (const auto& entry : raw_keywords)
        {
            const std::string_view view{entry};
            size_t                 pos = 0;
            while (pos < view.size())
            {
                const size_t sep = view.find_first_of(",;", pos);
                std::string_view token =
                    view.substr(pos, sep == std::string_view::npos ? view.size() - pos : sep - pos);
                while (!token.empty() && (token.front() == ' ' || token.front() == '\t' || token.front() == '\r' || token.front() == '\n'))
                {
                    token.remove_prefix(1);
                }
                while (!token.empty() && (token.back() == ' ' || token.back() == '\t' || token.back() == '\r' || token.back() == '\n'))
                {
                    token.remove_suffix(1);
                }
                if (!token.empty())
                {
                    out.emplace_back(token);
                }
                if (sep == std::string::npos)
                {
                    break;
                }
                pos = sep + 1;
            }
        }
        return out;
    }

    wxString short_export_format_label(const litrealm::export_format format)
    {
        switch (format)
        {
        case litrealm::export_format::original:
            return _("Original");
        case litrealm::export_format::fb2_zip:
            return "FB2.ZIP";
        case litrealm::export_format::epub2:
            return "EPUB 2";
        case litrealm::export_format::epub3:
            return "EPUB 3";
        case litrealm::export_format::kepub2:
            return "KEPUB";
        case litrealm::export_format::kepub3:
            return "KEPUB 3";
        case litrealm::export_format::txt:
            return "TXT";
        case litrealm::export_format::markdown:
            return "Markdown";
        }
        return _("Original");
    }
}
