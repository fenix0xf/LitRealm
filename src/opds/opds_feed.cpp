#include "pch.hpp"

#include "opds/opds_feed.hpp"

#include "ui/Genres.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>

namespace litrealm::opds
{
    namespace
    {
        constexpr std::string_view mime_nav = "application/atom+xml;profile=opds-catalog;kind=navigation;charset=utf-8";
        constexpr std::string_view mime_acq = "application/atom+xml;profile=opds-catalog;kind=acquisition;charset=utf-8";

        std::string_view status_reason(const int status) noexcept
        {
            switch (status)
            {
            case 200: return "OK";
            case 206: return "Partial Content";
            case 302: return "Found";
            case 304: return "Not Modified";
            case 400: return "Bad Request";
            case 401: return "Unauthorized";
            case 404: return "Not Found";
            case 405: return "Method Not Allowed";
            case 413: return "Payload Too Large";
            case 414: return "URI Too Long";
            case 416: return "Range Not Satisfiable";
            case 431: return "Request Header Fields Too Large";
            case 500: return "Internal Server Error";
            case 503: return "Service Unavailable";
            default:  return "Error";
            }
        }

        std::string_view trim_ows(std::string_view sv) noexcept
        {
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
            {
                sv.remove_prefix(1);
            }
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
            {
                sv.remove_suffix(1);
            }
            return sv;
        }

        bool ascii_iequal(const std::string_view a, const std::string_view b) noexcept
        {
            if (a.size() != b.size()) return false;
            for (size_t i = 0; i < a.size(); ++i)
            {
                const unsigned char ca = static_cast<unsigned char>(a[i]);
                const unsigned char cb = static_cast<unsigned char>(b[i]);
                const unsigned char la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca - 'A' + 'a') : ca;
                const unsigned char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb - 'A' + 'a') : cb;
                if (la != lb) return false;
            }
            return true;
        }

        int hex_nibble(const char c) noexcept
        {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        }

        bool constant_time_equal(const std::string_view a, const std::string_view b) noexcept
        {
            const size_t max_len = std::max(a.size(), b.size());
            unsigned char diff   = (a.size() == b.size()) ? 0u : 1u;
            for (size_t i = 0; i < max_len; ++i)
            {
                const unsigned char ca = i < a.size() ? static_cast<unsigned char>(a[i]) : 0u;
                const unsigned char cb = i < b.size() ? static_cast<unsigned char>(b[i]) : 0u;
                diff |= static_cast<unsigned char>(ca ^ cb);
            }
            return diff == 0u;
        }

        std::optional<std::string> base64_decode_strict(const std::string_view encoded)
        {
            static constexpr std::array<int8_t, 256> table = []() constexpr
            {
                std::array<int8_t, 256> t{};
                t.fill(-1);
                for (int i = 0; i < 26; ++i) t[static_cast<size_t>('A' + i)] = static_cast<int8_t>(i);
                for (int i = 0; i < 26; ++i) t[static_cast<size_t>('a' + i)] = static_cast<int8_t>(26 + i);
                for (int i = 0; i < 10; ++i) t[static_cast<size_t>('0' + i)] = static_cast<int8_t>(52 + i);
                t[static_cast<size_t>('+')] = 62;
                t[static_cast<size_t>('/')] = 63;
                return t;
            }();

            if (encoded.empty())
            {
                return std::string{};
            }
            if ((encoded.size() % 4) != 0)
            {
                return std::nullopt;
            }

            std::string out;
            out.reserve((encoded.size() * 3) / 4);

            for (size_t i = 0; i < encoded.size(); i += 4)
            {
                const unsigned char c0 = static_cast<unsigned char>(encoded[i]);
                const unsigned char c1 = static_cast<unsigned char>(encoded[i + 1]);
                const unsigned char c2 = static_cast<unsigned char>(encoded[i + 2]);
                const unsigned char c3 = static_cast<unsigned char>(encoded[i + 3]);

                const int8_t d0 = table[c0];
                const int8_t d1 = table[c1];
                if (d0 < 0 || d1 < 0) return std::nullopt;

                const bool last_block = (i + 4 == encoded.size());
                if (c2 == '=')
                {
                    if (!last_block || c3 != '=') return std::nullopt;
                    out.push_back(static_cast<char>((static_cast<uint32_t>(d0) << 2) | (static_cast<uint32_t>(d1) >> 4)));
                    break;
                }
                const int8_t d2 = table[c2];
                if (d2 < 0) return std::nullopt;

                if (c3 == '=')
                {
                    if (!last_block) return std::nullopt;
                    out.push_back(static_cast<char>((static_cast<uint32_t>(d0) << 2) | (static_cast<uint32_t>(d1) >> 4)));
                    out.push_back(static_cast<char>(((static_cast<uint32_t>(d1) & 0x0Fu) << 4) | (static_cast<uint32_t>(d2) >> 2)));
                    break;
                }
                const int8_t d3 = table[c3];
                if (d3 < 0) return std::nullopt;

                const uint32_t triple = (static_cast<uint32_t>(d0) << 18)
                                      | (static_cast<uint32_t>(d1) << 12)
                                      | (static_cast<uint32_t>(d2) << 6)
                                      | static_cast<uint32_t>(d3);
                out.push_back(static_cast<char>((triple >> 16) & 0xFFu));
                out.push_back(static_cast<char>((triple >> 8) & 0xFFu));
                out.push_back(static_cast<char>(triple & 0xFFu));
            }
            return out;
        }

        struct page_bounds
        {
            size_t start{};
            size_t end{};
            bool   has_prev{};
            bool   has_next{};
        };

        page_bounds compute_page_bounds(const size_t total, const size_t page) noexcept
        {
            const size_t safe_page   = (page == 0) ? 1 : page;
            const size_t total_pages = (total == 0) ? 1 : ((total - 1) / opds_page_size + 1);
            if (safe_page > total_pages)
            {
                return page_bounds{.start = total, .end = total, .has_prev = false, .has_next = false};
            }
            const size_t start = (safe_page - 1) * opds_page_size;
            const size_t end   = std::min(total, start + opds_page_size);
            return page_bounds{
                .start    = start,
                .end      = end,
                .has_prev = safe_page > 1,
                .has_next = end < total,
            };
        }

        std::string_view opds_format_title(const export_format fmt) noexcept
        {
            switch (fmt)
            {
            case export_format::original: return "Original";
            case export_format::fb2_zip:  return "FB2.ZIP";
            case export_format::epub2:    return "EPUB 2";
            case export_format::epub3:    return "EPUB 3";
            case export_format::kepub2:   return "KEPUB";
            case export_format::kepub3:   return "KEPUB 3";
            case export_format::txt:      return "TXT";
            case export_format::markdown: return "Markdown";
            }
            return "Original";
        }

        bool etag_matches(const std::string_view if_none_match, const std::string_view current_etag) noexcept
        {
            if (if_none_match.empty() || current_etag.empty())
            {
                return false;
            }
            auto strip_weak = [](std::string_view sv) noexcept -> std::string_view
            {
                sv = trim_ows(sv);
                if (sv.size() >= 2 && (sv[0] == 'W' || sv[0] == 'w') && sv[1] == '/')
                {
                    sv.remove_prefix(2);
                }
                return trim_ows(sv);
            };

            const std::string_view target = strip_weak(current_etag);
            size_t                 pos    = 0;
            while (pos < if_none_match.size())
            {
                const size_t comma = if_none_match.find(',', pos);
                const auto   part  = trim_ows(if_none_match.substr(
                    pos, comma == std::string_view::npos ? if_none_match.size() - pos : comma - pos));
                if (part == "*")
                {
                    return true;
                }
                if (strip_weak(part) == target)
                {
                    return true;
                }
                if (comma == std::string_view::npos) break;
                pos = comma + 1;
            }
            return false;
        }

        enum class range_parse_kind
        {
            none,
            single,
            unsatisfiable,
            ignore_multi,
        };

        struct parsed_range
        {
            range_parse_kind kind{range_parse_kind::none};
            size_t           start{};
            size_t           end{}; // inclusive
        };

        bool is_valid_host_header(const std::string_view raw) noexcept
        {
            const auto h = trim_ows(raw);
            if (h.empty() || h.size() > 128)
            {
                return false;
            }

            std::string_view host_part = h;
            std::string_view port_part;
            if (h.front() == '[')
            {
                const size_t rb = h.find(']');
                if (rb == std::string_view::npos) return false;
                host_part = h.substr(1, rb - 1);
                if (rb + 1 < h.size())
                {
                    if (h[rb + 1] != ':') return false;
                    port_part = h.substr(rb + 2);
                }
                for (const unsigned char c : host_part)
                {
                    const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == ':';
                    if (!ok) return false;
                }
            }
            else
            {
                if (const size_t colon = h.find(':'); colon != std::string_view::npos)
                {
                    host_part = h.substr(0, colon);
                    port_part = h.substr(colon + 1);
                }
                if (host_part.empty()) return false;
                for (const unsigned char c : host_part)
                {
                    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                                 || (c >= '0' && c <= '9') || c == '.' || c == '-';
                    if (!ok) return false;
                }
            }

            if (!port_part.empty())
            {
                uint16_t   p{};
                const auto res = std::from_chars(port_part.data(), port_part.data() + port_part.size(), p);
                if (res.ec != std::errc{} || res.ptr != port_part.data() + port_part.size() || p == 0)
                {
                    return false;
                }
            }
            return true;
        }

        parsed_range parse_byte_range(std::string_view header, const size_t total) noexcept
        {
            header = trim_ows(header);
            if (header.empty())
            {
                return {};
            }
            if (header.size() < 6 || !ascii_iequal(header.substr(0, 6), "bytes="))
            {
                return {};
            }
            const auto spec = trim_ows(header.substr(6));
            if (spec.empty())
            {
                return {};
            }
            // RFC 9110: fall back cleanly to 200 OK on multi-range requests.
            if (spec.find(',') != std::string_view::npos)
            {
                return {.kind = range_parse_kind::ignore_multi};
            }
            const size_t dash = spec.find('-');
            if (dash == std::string_view::npos)
            {
                return {};
            }

            const auto lhs = trim_ows(spec.substr(0, dash));
            const auto rhs = trim_ows(spec.substr(dash + 1));

            if (total == 0)
            {
                return {.kind = range_parse_kind::unsatisfiable};
            }

            if (lhs.empty())
            {
                // Suffix range: bytes=-N
                if (rhs.empty())
                {
                    return {};
                }
                uint64_t   suffix{};
                const auto res = std::from_chars(rhs.data(), rhs.data() + rhs.size(), suffix);
                if (res.ec != std::errc{} || res.ptr != rhs.data() + rhs.size())
                {
                    return {};
                }
                if (suffix == 0)
                {
                    return {.kind = range_parse_kind::unsatisfiable};
                }
                const size_t count = static_cast<size_t>(std::min<uint64_t>(suffix, total));
                return {.kind = range_parse_kind::single, .start = total - count, .end = total - 1};
            }

            uint64_t   start{};
            const auto sres = std::from_chars(lhs.data(), lhs.data() + lhs.size(), start);
            if (sres.ec != std::errc{} || sres.ptr != lhs.data() + lhs.size())
            {
                return {};
            }
            if (start >= total)
            {
                return {.kind = range_parse_kind::unsatisfiable};
            }

            if (rhs.empty())
            {
                return {.kind = range_parse_kind::single, .start = static_cast<size_t>(start), .end = total - 1};
            }

            uint64_t   end{};
            const auto eres = std::from_chars(rhs.data(), rhs.data() + rhs.size(), end);
            if (eres.ec != std::errc{} || eres.ptr != rhs.data() + rhs.size() || end < start)
            {
                return {};
            }
            end = std::min<uint64_t>(end, total - 1);
            return {.kind = range_parse_kind::single, .start = static_cast<size_t>(start), .end = static_cast<size_t>(end)};
        }

        std::string normalized_ext_lower(const book_item& book)
        {
            std::string_view ext = book.file.ext;
            while (!ext.empty() && ext.front() == '.') ext.remove_prefix(1);
            while (!ext.empty() && ext.back() == '.') ext.remove_suffix(1);
            std::string out;
            out.reserve(ext.size());
            for (const unsigned char c : ext)
            {
                out.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
            }
            if (out == "zip" && book.file.name.size() >= 4
                && ascii_iequal(std::string_view{book.file.name}.substr(book.file.name.size() - 4), ".fb2"))
            {
                return "fb2.zip";
            }
            if (out == "epub" && book.file.name.size() >= 6
                && ascii_iequal(std::string_view{book.file.name}.substr(book.file.name.size() - 6), ".kepub"))
            {
                return "kepub.epub";
            }
            return out.empty() ? std::string{"fb2"} : out;
        }

        std::string genre_label_utf8(const catalog_snapshot& snap, const std::string_view code)
        {
            if (snap.genre_labels)
            {
                if (const auto it = snap.genre_labels->find(std::string{code}); it != snap.genre_labels->end())
                {
                    return it->second;
                }
            }
            if (const auto entry = ui::lookup_genre(code))
            {
                return std::string{entry->label_msgid};
            }
            return std::string{code};
        }

        std::string group_label_utf8(const catalog_snapshot& snap, const std::string_view group_id)
        {
            if (snap.genre_labels)
            {
                // Group labels stored under "@group:<id>" when available, else fallback to msgid.
                if (const auto it = snap.genre_labels->find("@group:" + std::string{group_id}); it != snap.genre_labels->end())
                {
                    return it->second;
                }
            }
            if (const auto grp = ui::lookup_genre_group(group_id))
            {
                return std::string{grp->label_msgid};
            }
            return std::string{group_id};
        }

        std::string catalog_display_title(const catalog_snapshot& snap)
        {
            if (snap.collection && !snap.collection->collection_name.empty())
            {
                return snap.collection->collection_name;
            }
            return "LitRealm Library";
        }

        void append_feed_header(std::string&           out,
                                const std::string_view feed_id,
                                const std::string_view title,
                                const std::string_view updated_iso,
                                const std::string_view self_href,
                                const std::string_view self_type,
                                const bool             with_opensearch_ns = false)
        {
            out.append("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
            out.append("<feed xmlns=\"http://www.w3.org/2005/Atom\" xmlns:dc=\"http://purl.org/dc/terms/\" xmlns:opds=\"http://opds-spec.org/2010/catalog\"");
            if (with_opensearch_ns)
            {
                out.append(" xmlns:opensearch=\"http://a9.com/-/spec/opensearch/1.1/\"");
            }
            out.append(">\n");
            out.append("  <id>");
            out.append(xml_escape_strict(feed_id));
            out.append("</id>\n  <title>");
            out.append(xml_escape_strict(title));
            out.append("</title>\n  <updated>");
            out.append(xml_escape_strict(updated_iso));
            out.append("</updated>\n");
            out.append("  <link rel=\"self\" href=\"");
            out.append(xml_escape_strict(self_href));
            out.append("\" type=\"");
            out.append(self_type);
            out.append("\"/>\n");
            out.append("  <link rel=\"start\" href=\"/opds\" type=\"");
            out.append(mime_nav);
            out.append("\"/>\n");
            out.append("  <link rel=\"search\" href=\"/opds/opensearch.xml\" type=\"application/opensearchdescription+xml\" title=\"Search\"/>\n");
        }

        void append_nav_entry(std::string&           out,
                              const std::string_view entry_id,
                              const std::string_view title,
                              const std::string_view content,
                              const std::string_view href,
                              const std::string_view link_type,
                              const std::string_view updated_iso)
        {
            out.append("  <entry>\n    <id>");
            out.append(xml_escape_strict(entry_id));
            out.append("</id>\n    <title>");
            out.append(xml_escape_strict(title));
            out.append("</title>\n    <updated>");
            out.append(xml_escape_strict(updated_iso));
            out.append("</updated>\n    <content type=\"text\">");
            out.append(xml_escape_strict(content));
            out.append("</content>\n    <link rel=\"subsection\" href=\"");
            out.append(xml_escape_strict(href));
            out.append("\" type=\"");
            out.append(link_type);
            out.append("\"/>\n  </entry>\n");
        }

        std::string page_href(const std::string_view base, const size_t page)
        {
            const char sep = (base.find('?') == std::string_view::npos) ? '?' : '&';
            return std::format("{}{}page={}", base, sep, page);
        }
    }

    std::optional<std::string_view> http_request::query_param(const std::string_view key) const noexcept
    {
        for (const auto& [k, v] : query)
        {
            if (k == key)
            {
                return v;
            }
        }
        return std::nullopt;
    }

    size_t http_request::page_param() const noexcept
    {
        if (const auto p = query_param("page"))
        {
            size_t     val = 1;
            const auto res = std::from_chars(p->data(), p->data() + p->size(), val);
            if (res.ec == std::errc{} && res.ptr == p->data() + p->size() && val >= 1)
            {
                return val;
            }
        }
        return 1;
    }

    std::string xml_escape_strict(const std::string_view utf8)
    {
        std::string out;
        out.reserve(utf8.size() + 16);

        const auto* u8  = reinterpret_cast<const utf8proc_uint8_t*>(utf8.data());
        const auto  len = static_cast<utf8proc_ssize_t>(utf8.size());

        for (utf8proc_ssize_t pos = 0; pos < len;)
        {
            utf8proc_int32_t cp{-1};
            const auto       step = utf8proc_iterate(u8 + pos, len - pos, &cp);
            if (step <= 0 || cp < 0)
            {
                // Replace invalid UTF-8 byte with U+FFFD so XML stays strictly well-formed.
                out.append("\xEF\xBF\xBD");
                ++pos;
                continue;
            }

            // XML 1.0 valid Char production: #x9 | #xA | #xD | [#x20-#xD7FF] | [#xE000-#xFFFD] | [#x10000-#x10FFFF]
            const bool xml_valid = (cp == 0x09 || cp == 0x0A || cp == 0x0D
                                    || (cp >= 0x20 && cp <= 0xD7FF)
                                    || (cp >= 0xE000 && cp <= 0xFFFD)
                                    || (cp >= 0x10000 && cp <= 0x10FFFF));
            if (!xml_valid)
            {
                pos += step;
                continue;
            }

            switch (cp)
            {
            case '&':  out.append("&amp;"); break;
            case '<':  out.append("&lt;"); break;
            case '>':  out.append("&gt;"); break;
            case '"':  out.append("&quot;"); break;
            case '\'': out.append("&apos;"); break;
            default:   out.append(utf8.data() + pos, static_cast<size_t>(step)); break;
            }

            pos += step;
        }
        return out;
    }

    std::string percent_encode_segment(const std::string_view raw)
    {
        static constexpr char hex[] = "0123456789ABCDEF";
        std::string           out;
        out.reserve(raw.size() * 2);
        for (const unsigned char c : raw)
        {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                || c == '-' || c == '_' || c == '.' || c == '~')
            {
                out.push_back(static_cast<char>(c));
            }
            else
            {
                out.push_back('%');
                out.push_back(hex[c >> 4]);
                out.push_back(hex[c & 0x0Fu]);
            }
        }
        return out;
    }

    std::string percent_decode(const std::string_view raw, const bool plus_as_space)
    {
        std::string out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ++i)
        {
            if (raw[i] == '+' && plus_as_space)
            {
                out.push_back(' ');
            }
            else if (raw[i] == '%' && i + 2 < raw.size())
            {
                const int hi = hex_nibble(raw[i + 1]);
                const int lo = hex_nibble(raw[i + 2]);
                if (hi >= 0 && lo >= 0)
                {
                    out.push_back(static_cast<char>((hi << 4) | lo));
                    i += 2;
                    continue;
                }
                out.push_back(raw[i]);
            }
            else
            {
                out.push_back(raw[i]);
            }
        }
        return out;
    }

    http_request parse_http_request(const std::string_view header_block)
    {
        http_request req;
        if (header_block.size() > max_http_header_size)
        {
            req.parse_error_status = 431;
            req.keep_alive         = false;
            return req;
        }

        const size_t line_end = header_block.find("\r\n");
        if (line_end == std::string_view::npos)
        {
            req.parse_error_status = 400;
            req.keep_alive         = false;
            return req;
        }

        const std::string_view req_line = header_block.substr(0, line_end);
        const size_t           sp1      = req_line.find(' ');
        if (sp1 == std::string_view::npos)
        {
            req.parse_error_status = 400;
            req.keep_alive         = false;
            return req;
        }
        const size_t sp2 = req_line.find(' ', sp1 + 1);
        if (sp2 == std::string_view::npos)
        {
            req.parse_error_status = 400;
            req.keep_alive         = false;
            return req;
        }

        req.method               = std::string{req_line.substr(0, sp1)};
        const auto target_sv     = req_line.substr(sp1 + 1, sp2 - sp1 - 1);
        const auto version_sv    = trim_ows(req_line.substr(sp2 + 1));

        if (target_sv.size() > max_http_uri_size)
        {
            req.parse_error_status = 414;
            req.keep_alive         = false;
            return req;
        }

        if (req.method != "GET" && req.method != "HEAD")
        {
            req.parse_error_status = 405;
            req.keep_alive         = false;
            return req;
        }

        if (version_sv == "HTTP/1.0")
        {
            req.keep_alive = false;
        }
        else if (version_sv == "HTTP/1.1")
        {
            req.keep_alive = true;
        }
        else
        {
            req.parse_error_status = 400;
            req.keep_alive         = false;
            return req;
        }

        req.raw_target = std::string{target_sv};
        const size_t qpos = target_sv.find('?');
        const auto   path_sv = (qpos == std::string_view::npos) ? target_sv : target_sv.substr(0, qpos);
        const auto   query_sv = (qpos == std::string_view::npos) ? std::string_view{} : target_sv.substr(qpos + 1);

        if (!path_sv.starts_with('/'))
        {
            req.parse_error_status = 400;
            req.keep_alive         = false;
            return req;
        }

        req.raw_path = std::string{path_sv};

        // Split path segments on '/' BEFORE percent-decoding; never decode '+' in path segments.
        size_t pos = 0;
        while (pos < path_sv.size())
        {
            while (pos < path_sv.size() && path_sv[pos] == '/') ++pos;
            if (pos >= path_sv.size()) break;
            const size_t next = path_sv.find('/', pos);
            const auto   seg  = path_sv.substr(pos, next == std::string_view::npos ? path_sv.size() - pos : next - pos);
            req.segments.push_back(percent_decode(seg, false));
            if (next == std::string_view::npos) break;
            pos = next + 1;
        }

        // Parse query parameters ('+' decoded as space in query strings only).
        pos = 0;
        while (pos < query_sv.size())
        {
            const size_t amp  = query_sv.find('&', pos);
            const auto   pair = query_sv.substr(pos, amp == std::string_view::npos ? query_sv.size() - pos : amp - pos);
            if (!pair.empty())
            {
                const size_t eq = pair.find('=');
                if (eq == std::string_view::npos)
                {
                    req.query.emplace_back(percent_decode(pair, true), std::string{});
                }
                else
                {
                    req.query.emplace_back(percent_decode(pair.substr(0, eq), true),
                                           percent_decode(pair.substr(eq + 1), true));
                }
            }
            if (amp == std::string_view::npos) break;
            pos = amp + 1;
        }

        // Parse headers.
        size_t hpos       = line_end + 2;
        size_t host_count = 0;
        while (hpos < header_block.size())
        {
            const size_t next_crlf = header_block.find("\r\n", hpos);
            if (next_crlf == std::string_view::npos || next_crlf == hpos)
            {
                break;
            }
            const auto   line  = header_block.substr(hpos, next_crlf - hpos);
            const size_t colon = line.find(':');
            if (colon != std::string_view::npos)
            {
                const auto name = trim_ows(line.substr(0, colon));
                const auto val  = trim_ows(line.substr(colon + 1));
                if (ascii_iequal(name, "host"))
                {
                    ++host_count;
                    req.host = std::string{val};
                }
                else if (ascii_iequal(name, "authorization"))
                {
                    req.authorization = std::string{val};
                }
                else if (ascii_iequal(name, "if-none-match"))
                {
                    req.if_none_match = std::string{val};
                }
                else if (ascii_iequal(name, "if-range"))
                {
                    req.if_range = std::string{val};
                }
                else if (ascii_iequal(name, "range"))
                {
                    req.range = std::string{val};
                }
                else if (ascii_iequal(name, "connection"))
                {
                    if (ascii_iequal(val, "close")) req.keep_alive = false;
                    else if (ascii_iequal(val, "keep-alive")) req.keep_alive = true;
                }
                else if (ascii_iequal(name, "transfer-encoding"))
                {
                    req.parse_error_status = 400;
                    req.keep_alive         = false;
                    return req;
                }
                else if (ascii_iequal(name, "content-length"))
                {
                    size_t     cl  = 0;
                    const auto res = std::from_chars(val.data(), val.data() + val.size(), cl);
                    if (res.ec != std::errc{} || res.ptr != val.data() + val.size() || cl != 0)
                    {
                        req.parse_error_status = 400;
                        req.keep_alive         = false;
                        return req;
                    }
                }
            }
            hpos = next_crlf + 2;
        }

        if (host_count > 1 || (version_sv == "HTTP/1.1" && (host_count == 0 || !is_valid_host_header(req.host))))
        {
            req.parse_error_status = 400;
            req.keep_alive         = false;
        }

        return req;
    }

    bool verify_basic_auth(const std::string_view auth_header,
                           const std::string_view expected_user,
                           const std::string_view expected_pass) noexcept
    {
        if (expected_user.empty() && expected_pass.empty())
        {
            return true;
        }
        const auto trimmed = trim_ows(auth_header);
        if (trimmed.size() < 7 || !ascii_iequal(trimmed.substr(0, 6), "basic "))
        {
            return false;
        }
        const auto decoded = base64_decode_strict(trim_ows(trimmed.substr(6)));
        if (!decoded)
        {
            return false;
        }
        const size_t colon = decoded->find(':');
        if (colon == std::string::npos)
        {
            return false;
        }
        const std::string_view user = std::string_view{*decoded}.substr(0, colon);
        const std::string_view pass = std::string_view{*decoded}.substr(colon + 1);
        const bool             u_ok = constant_time_equal(user, expected_user);
        const bool             p_ok = constant_time_equal(pass, expected_pass);
        return u_ok && p_ok;
    }

    std::string sanitize_host_header(const std::string_view raw_host, const std::string_view fallback_host_port)
    {
        const auto h = trim_ows(raw_host);
        return is_valid_host_header(h) ? std::string{h} : std::string{fallback_host_port};
    }

    http_wire_response build_http_response(const http_response_spec& spec,
                                           const std::string_view    if_none_match,
                                           const std::string_view    range_header,
                                           const std::string_view    if_range)
    {
        if (spec.status == 200 && !spec.etag.empty() && etag_matches(if_none_match, spec.etag))
        {
            std::string resp = std::format(
                "HTTP/1.1 304 Not Modified\r\n"
                "ETag: {}\r\n",
                spec.etag);
            for (const auto& [k, v] : spec.extra_headers)
            {
                resp.append(k);
                resp.append(": ");
                resp.append(v);
                resp.append("\r\n");
            }
            resp.append(std::format("Connection: {}\r\n\r\n", spec.keep_alive ? "keep-alive" : "close"));
            return http_wire_response{.header = std::move(resp)};
        }

        int                        effective_status = spec.status;
        std::span<const std::byte> slice            = spec.body;
        std::string                content_range_hdr;

        if (spec.status == 200 && !spec.head_only && spec.accept_ranges && !range_header.empty())
        {
            bool range_allowed = true;
            if (!if_range.empty())
            {
                range_allowed = !spec.etag.empty() && trim_ows(if_range) == spec.etag;
            }
            if (range_allowed)
            {
                const auto parsed = parse_byte_range(range_header, spec.body.size());
                if (parsed.kind == range_parse_kind::unsatisfiable)
                {
                    return http_wire_response{.header = std::format(
                        "HTTP/1.1 416 Range Not Satisfiable\r\n"
                        "Content-Range: bytes */{}\r\n"
                        "Content-Length: 0\r\n"
                        "Connection: {}\r\n\r\n",
                        spec.body.size(),
                        spec.keep_alive ? "keep-alive" : "close")};
                }
                if (parsed.kind == range_parse_kind::single)
                {
                    effective_status  = 206;
                    slice             = spec.body.subspan(parsed.start, parsed.end - parsed.start + 1);
                    content_range_hdr = std::format("bytes {}-{}/{}", parsed.start, parsed.end, spec.body.size());
                }
            }
        }

        std::string head;
        head.reserve(384);
        head.append(std::format("HTTP/1.1 {} {}\r\n", effective_status, status_reason(effective_status)));
        head.append(std::format("Content-Type: {}\r\n", spec.content_type));
        head.append(std::format("Content-Length: {}\r\n", slice.size()));
        if (spec.accept_ranges)
        {
            head.append("Accept-Ranges: bytes\r\n");
        }
        if (!content_range_hdr.empty())
        {
            head.append(std::format("Content-Range: {}\r\n", content_range_hdr));
        }
        if (!spec.etag.empty())
        {
            head.append(std::format("ETag: {}\r\n", spec.etag));
        }
        for (const auto& [k, v] : spec.extra_headers)
        {
            head.append(k);
            head.append(": ");
            head.append(v);
            head.append("\r\n");
        }
        head.append(std::format("Connection: {}\r\n\r\n", spec.keep_alive ? "keep-alive" : "close"));

        if (spec.body_owner && !spec.head_only && !slice.empty())
        {
            return http_wire_response{
                .header     = std::move(head),
                .body_owner = spec.body_owner,
                .body       = slice,
            };
        }
        if (!spec.head_only && !slice.empty())
        {
            head.append(reinterpret_cast<const char*>(slice.data()), slice.size());
        }
        return http_wire_response{.header = std::move(head)};
    }

    http_wire_response build_simple_response(const int                                        status,
                                             const std::string_view                           content_type,
                                             const std::string_view                           body,
                                             const bool                                       head_only,
                                             const bool                                       keep_alive,
                                             std::vector<std::pair<std::string, std::string>> extra_headers)
    {
        http_response_spec spec;
        spec.status        = status;
        spec.content_type  = std::string{content_type};
        spec.extra_headers = std::move(extra_headers);
        spec.body          = std::span<const std::byte>{reinterpret_cast<const std::byte*>(body.data()), body.size()};
        spec.head_only     = head_only;
        spec.keep_alive    = keep_alive;
        return build_http_response(spec);
    }

    std::string format_content_disposition(const book_item& book, const export_format format)
    {
        export_options opts_utf8{
            .filename_template = default_filename_template,
            .format            = format,
            .transliterate     = false,
        };
        export_options opts_ascii{
            .filename_template = default_filename_template,
            .format            = format,
            .transliterate     = true,
        };

        std::string utf8_name  = make_export_filename(book, opts_utf8).value_or(std::format("book-{}", book.unique_id));
        std::string ascii_name = make_export_filename(book, opts_ascii).value_or(std::format("book-{}", book.unique_id));

        // Flat basename only + strip header-unsafe characters (/, \, ", ;, \r, \n).
        auto sanitize_flat = [](std::string s, const bool ascii_only) -> std::string
        {
            if (const auto slash = s.find_last_of("/\\"); slash != std::string::npos)
            {
                s = s.substr(slash + 1);
            }
            std::string clean;
            clean.reserve(s.size());
            for (const unsigned char c : s)
            {
                if (c < 0x20u || c == '"' || c == ';' || c == '\\' || c == '/')
                {
                    clean.push_back('_');
                }
                else if (ascii_only && c >= 0x7Fu)
                {
                    clean.push_back('_');
                }
                else
                {
                    clean.push_back(static_cast<char>(c));
                }
            }
            return clean.empty() ? std::string{"book"} : clean;
        };

        utf8_name  = sanitize_flat(std::move(utf8_name), false);
        ascii_name = sanitize_flat(std::move(ascii_name), true);

        return std::format("attachment; filename=\"{}\"; filename*=UTF-8''{}",
                           ascii_name,
                           percent_encode_segment(utf8_name));
    }

    std::string resolve_download_mime(const book_item& book, const export_format format)
    {
        switch (format)
        {
        case export_format::fb2_zip:  return "application/fb2+zip";
        case export_format::epub2:
        case export_format::epub3:
        case export_format::kepub2:
        case export_format::kepub3:   return "application/epub+zip";
        case export_format::txt:      return "text/plain; charset=utf-8";
        case export_format::markdown: return "text/markdown; charset=utf-8";
        case export_format::original: break;
        }

        const std::string ext = normalized_ext_lower(book);
        if (ext == "fb2")                      return "application/x-fictionbook+xml";
        if (ext == "fb2.zip")                  return "application/fb2+zip";
        if (ext == "epub" || ext == "kepub.epub") return "application/epub+zip";
        if (ext == "pdf")                      return "application/pdf";
        if (ext == "djvu" || ext == "djv")     return "image/vnd.djvu";
        if (ext == "txt")                      return "text/plain; charset=utf-8";
        if (ext == "md" || ext == "markdown")  return "text/markdown; charset=utf-8";
        if (ext == "mobi" || ext == "prc")     return "application/x-mobipocket-ebook";
        if (ext == "azw3")                     return "application/vnd.amazon.ebook";
        return "application/octet-stream";
    }

    bool book_supports_cover(const book_item& book) noexcept
    {
        const std::string ext = normalized_ext_lower(book);
        return ext == "fb2" || ext == "fb2.zip";
    }

    std::string render_root_feed(const catalog_snapshot& snap, const user_library_view* user_view)
    {
        std::string out;
        out.reserve(2048);
        append_feed_header(out, "urn:litrealm:opds:root", catalog_display_title(snap), snap.updated_iso, "/opds", mime_nav);

        if (snap.index)
        {
            append_nav_entry(out,
                             "urn:litrealm:opds:recent",
                             "Recent Books",
                             std::format("{} books", snap.index->active_book_count),
                             "/opds/recent",
                             mime_acq,
                             snap.updated_iso);
            append_nav_entry(out,
                             "urn:litrealm:opds:genres",
                             "By Genre",
                             std::format("{} categories", snap.index->genre_groups.size()),
                             "/opds/genres",
                             mime_nav,
                             snap.updated_iso);
            append_nav_entry(out,
                             "urn:litrealm:opds:authors",
                             "By Author",
                             std::format("{} authors", snap.index->author_buckets.size()),
                             "/opds/authors",
                             mime_nav,
                             snap.updated_iso);
            append_nav_entry(out,
                             "urn:litrealm:opds:series",
                             "By Series",
                             std::format("{} series", snap.index->series_buckets.size()),
                             "/opds/series",
                             mime_nav,
                             snap.updated_iso);
        }

        if (user_view && !user_view->entries.empty())
        {
            append_nav_entry(out,
                             "urn:litrealm:opds:shelves",
                             "My Library",
                             std::format("{} tagged books", user_view->entries.size()),
                             "/opds/shelves",
                             mime_nav,
                             snap.updated_iso);
        }

        out.append("</feed>\n");
        return out;
    }

    std::string render_opensearch_xml(const std::string_view safe_host, const std::string_view catalog_title)
    {
        return std::format(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<OpenSearchDescription xmlns=\"http://a9.com/-/spec/opensearch/1.1/\">\n"
            "  <ShortName>{}</ShortName>\n"
            "  <Description>Search books in {}</Description>\n"
            "  <InputEncoding>UTF-8</InputEncoding>\n"
            "  <OutputEncoding>UTF-8</OutputEncoding>\n"
            "  <Url type=\"application/atom+xml;profile=opds-catalog;kind=acquisition\" "
            "template=\"http://{}/opds/search?q={{searchTerms}}\"/>\n"
            "</OpenSearchDescription>\n",
            xml_escape_strict(catalog_title),
            xml_escape_strict(catalog_title),
            xml_escape_strict(safe_host));
    }

    std::string render_genres_root_feed(const catalog_snapshot& snap)
    {
        std::string out;
        out.reserve(4096);
        append_feed_header(out, "urn:litrealm:opds:genres", "Genres", snap.updated_iso, "/opds/genres", mime_nav);
        if (snap.index)
        {
            for (const auto& grp : snap.index->genre_groups)
            {
                append_nav_entry(out,
                                 "urn:litrealm:opds:genres:" + grp.group_id,
                                 group_label_utf8(snap, grp.group_id),
                                 std::format("{} books", grp.total_books),
                                 "/opds/genres/" + percent_encode_segment(grp.group_id),
                                 mime_nav,
                                 snap.updated_iso);
            }
        }
        out.append("</feed>\n");
        return out;
    }

    std::string render_genre_group_feed(const catalog_snapshot& snap, const std::string_view group_id)
    {
        if (!snap.index) return {};
        const auto git = std::ranges::find(snap.index->genre_groups, group_id, &opds_genre_group::group_id);
        if (git == snap.index->genre_groups.end()) return {};

        std::string out;
        out.reserve(4096);
        const std::string self_href = "/opds/genres/" + percent_encode_segment(group_id);
        append_feed_header(out,
                           "urn:litrealm:opds:genres:" + std::string{group_id},
                           group_label_utf8(snap, group_id),
                           snap.updated_iso,
                           self_href,
                           mime_nav);
        for (const size_t bi : git->subgenre_indices)
        {
            const auto& b = snap.index->genre_buckets[bi];
            append_nav_entry(out,
                             "urn:litrealm:opds:genre:" + b.key,
                             genre_label_utf8(snap, b.key),
                             std::format("{} books", b.count),
                             "/opds/genre/" + percent_encode_segment(b.key),
                             mime_acq,
                             snap.updated_iso);
        }
        out.append("</feed>\n");
        return out;
    }

    namespace
    {
        std::string render_prefix_root(const catalog_snapshot&           snap,
                                       const std::vector<prefix_bucket>& prefixes_1,
                                       const std::string_view            kind,
                                       const std::string_view            title)
        {
            std::string out;
            out.reserve(4096);
            const std::string self = "/opds/" + std::string{kind};
            append_feed_header(out, "urn:litrealm:opds:" + std::string{kind}, title, snap.updated_iso, self, mime_nav);
            for (const auto& p : prefixes_1)
            {
                append_nav_entry(out,
                                 std::format("urn:litrealm:opds:{}:prefix:{}", kind, p.prefix),
                                 p.prefix,
                                 std::format("{} entries", p.bucket_count),
                                 std::format("/opds/{}/prefix/{}", kind, percent_encode_segment(p.prefix)),
                                 mime_nav,
                                 snap.updated_iso);
            }
            out.append("</feed>\n");
            return out;
        }

        std::string render_bucket_page(const catalog_snapshot&        snap,
                                       const std::vector<csr_bucket>& buckets,
                                       const prefix_bucket&           pb,
                                       const std::string_view         kind_plural,
                                       const std::string_view         kind_singular,
                                       const std::string_view         base,
                                       const std::string_view         feed_id,
                                       const std::string_view         title,
                                       const size_t                   page)
        {
            const auto bounds = compute_page_bounds(pb.bucket_count, page);

            std::string out;
            append_feed_header(out,
                               feed_id,
                               title,
                               snap.updated_iso,
                               page > 1 ? page_href(base, page) : base,
                               mime_nav);
            if (bounds.has_prev)
            {
                out.append(std::format("  <link rel=\"previous\" href=\"{}\" type=\"{}\"/>\n",
                                       xml_escape_strict(page_href(base, page - 1)),
                                       mime_nav));
            }
            if (bounds.has_next)
            {
                out.append(std::format("  <link rel=\"next\" href=\"{}\" type=\"{}\"/>\n",
                                       xml_escape_strict(page_href(base, page + 1)),
                                       mime_nav));
            }
            for (size_t i = bounds.start; i < bounds.end; ++i)
            {
                const size_t idx = pb.bucket_begin + i;
                const auto&  b   = buckets[idx];
                append_nav_entry(out,
                                 std::format("urn:litrealm:opds:{}:{}", kind_singular, idx),
                                 b.display,
                                 std::format("{} books", b.count),
                                 std::format("/opds/{}/{}", kind_singular, idx),
                                 mime_acq,
                                 snap.updated_iso);
            }
            out.append("</feed>\n");
            return out;
        }

        std::string render_prefix_drilldown(
            const catalog_snapshot&                                                      snap,
            const std::vector<csr_bucket>&                                               buckets,
            const std::vector<prefix_bucket>&                                            prefixes_1,
            const ankerl::unordered_dense::map<std::string, std::vector<prefix_bucket>>& prefixes_2,
            const std::string_view                                                       kind_plural,
            const std::string_view                                                       kind_singular,
            const std::string_view                                                       prefix1,
            const std::string_view                                                       prefix2,
            const size_t                                                                 page)
        {
            // Explicit level-2 route `/opds/<kind>/prefix/<p1>/<p2>`: unambiguous even when p2 == p1 (e.g. "в" for "в мире").
            if (!prefix2.empty())
            {
                const auto it2 = prefixes_2.find(std::string{prefix1});
                if (it2 == prefixes_2.end())
                {
                    return {};
                }
                const auto sit = std::ranges::find(it2->second, prefix2, &prefix_bucket::prefix);
                if (sit == it2->second.end())
                {
                    return {};
                }
                const std::string base = std::format("/opds/{}/prefix/{}/{}",
                                                     kind_plural,
                                                     percent_encode_segment(prefix1),
                                                     percent_encode_segment(prefix2));
                return render_bucket_page(snap,
                                          buckets,
                                          *sit,
                                          kind_plural,
                                          kind_singular,
                                          base,
                                          std::format("urn:litrealm:opds:{}:prefix:{}:{}", kind_plural, prefix1, prefix2),
                                          prefix2,
                                          page);
            }

            // Level-1 route `/opds/<kind>/prefix/<p1>`.
            if (const auto it1 = std::ranges::find(prefixes_1, prefix1, &prefix_bucket::prefix); it1 != prefixes_1.end())
            {
                if (it1->has_subprefixes)
                {
                    if (const auto it2 = prefixes_2.find(std::string{prefix1}); it2 != prefixes_2.end())
                    {
                        std::string out;
                        out.reserve(4096);
                        const std::string enc_p1 = percent_encode_segment(prefix1);
                        const std::string self   = std::format("/opds/{}/prefix/{}", kind_plural, enc_p1);
                        append_feed_header(out,
                                           std::format("urn:litrealm:opds:{}:prefix:{}", kind_plural, prefix1),
                                           prefix1,
                                           snap.updated_iso,
                                           self,
                                           mime_nav);
                        for (const auto& sub : it2->second)
                        {
                            append_nav_entry(out,
                                             std::format("urn:litrealm:opds:{}:prefix:{}:{}", kind_plural, prefix1, sub.prefix),
                                             sub.prefix,
                                             std::format("{} entries", sub.bucket_count),
                                             std::format("/opds/{}/prefix/{}/{}", kind_plural, enc_p1, percent_encode_segment(sub.prefix)),
                                             mime_nav,
                                             snap.updated_iso);
                        }
                        out.append("</feed>\n");
                        return out;
                    }
                }

                const std::string base = std::format("/opds/{}/prefix/{}", kind_plural, percent_encode_segment(prefix1));
                return render_bucket_page(snap,
                                          buckets,
                                          *it1,
                                          kind_plural,
                                          kind_singular,
                                          base,
                                          std::format("urn:litrealm:opds:{}:prefix:{}", kind_plural, prefix1),
                                          prefix1,
                                          page);
            }

            // Legacy direct 2-codepoint fallback `/opds/<kind>/prefix/<p2>`.
            for (const auto& [p1, subs] : prefixes_2)
            {
                if (const auto sit = std::ranges::find(subs, prefix1, &prefix_bucket::prefix); sit != subs.end())
                {
                    const std::string base = std::format("/opds/{}/prefix/{}/{}",
                                                         kind_plural,
                                                         percent_encode_segment(p1),
                                                         percent_encode_segment(prefix1));
                    return render_bucket_page(snap,
                                              buckets,
                                              *sit,
                                              kind_plural,
                                              kind_singular,
                                              base,
                                              std::format("urn:litrealm:opds:{}:prefix:{}:{}", kind_plural, p1, prefix1),
                                              prefix1,
                                              page);
                }
            }

            return {};
        }
    }

    std::string render_authors_root_feed(const catalog_snapshot& snap)
    {
        if (!snap.index) return {};
        return render_prefix_root(snap, snap.index->author_prefixes_1, "authors", "Authors");
    }

    std::string render_authors_prefix_feed(const catalog_snapshot& snap,
                                           const std::string_view  prefix1,
                                           const size_t            page,
                                           const std::string_view  prefix2)
    {
        if (!snap.index) return {};
        return render_prefix_drilldown(snap,
                                       snap.index->author_buckets,
                                       snap.index->author_prefixes_1,
                                       snap.index->author_prefixes_2,
                                       "authors",
                                       "author",
                                       prefix1,
                                       prefix2,
                                       page);
    }

    std::string render_series_root_feed(const catalog_snapshot& snap)
    {
        if (!snap.index) return {};
        return render_prefix_root(snap, snap.index->series_prefixes_1, "series", "Series");
    }

    std::string render_series_prefix_feed(const catalog_snapshot& snap,
                                          const std::string_view  prefix1,
                                          const size_t            page,
                                          const std::string_view  prefix2)
    {
        if (!snap.index) return {};
        return render_prefix_drilldown(snap,
                                       snap.index->series_buckets,
                                       snap.index->series_prefixes_1,
                                       snap.index->series_prefixes_2,
                                       "series",
                                       "series",
                                       prefix1,
                                       prefix2,
                                       page);
    }

    std::string render_shelves_root_feed(const catalog_snapshot& snap, const user_library_view* user_view)
    {
        std::string out;
        out.reserve(4096);
        append_feed_header(out, "urn:litrealm:opds:shelves", "My Library", snap.updated_iso, "/opds/shelves", mime_nav);

        uint32_t fav_cnt     = 0;
        uint32_t want_cnt    = 0;
        uint32_t reading_cnt = 0;
        uint32_t read_cnt    = 0;
        ankerl::unordered_dense::map<std::string, uint32_t> shelf_counts;

        if (user_view && snap.collection)
        {
            for (const auto& [id, e] : user_view->entries)
            {
                const auto bit = snap.collection->data.find(id);
                if (bit == snap.collection->data.end() || bit->second.is_deleted) continue;
                if (e.favorite) ++fav_cnt;
                if (e.status == reading_status::want) ++want_cnt;
                else if (e.status == reading_status::reading) ++reading_cnt;
                else if (e.status == reading_status::read) ++read_cnt;
                for (const auto& s : e.shelves) ++shelf_counts[s];
            }
        }

        append_nav_entry(out, "urn:litrealm:opds:status:fav", "Favorites", std::format("{} books", fav_cnt), "/opds/status/fav", mime_acq, snap.updated_iso);
        append_nav_entry(out, "urn:litrealm:opds:status:want", "Want to read", std::format("{} books", want_cnt), "/opds/status/want", mime_acq, snap.updated_iso);
        append_nav_entry(out, "urn:litrealm:opds:status:reading", "Reading", std::format("{} books", reading_cnt), "/opds/status/reading", mime_acq, snap.updated_iso);
        append_nav_entry(out, "urn:litrealm:opds:status:read", "Read", std::format("{} books", read_cnt), "/opds/status/read", mime_acq, snap.updated_iso);

        std::vector<std::pair<std::string, uint32_t>> shelves(shelf_counts.begin(), shelf_counts.end());
        std::ranges::sort(shelves, [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [name, cnt] : shelves)
        {
            append_nav_entry(out,
                             "urn:litrealm:opds:shelf:" + name,
                             name,
                             std::format("{} books", cnt),
                             "/opds/shelf/" + percent_encode_segment(name),
                             mime_acq,
                             snap.updated_iso);
        }

        out.append("</feed>\n");
        return out;
    }

    std::string render_acquisition_feed(const catalog_snapshot&             snap,
                                        const std::string_view              feed_id,
                                        const std::string_view              title,
                                        const std::string_view              base_href,
                                        const std::span<const book_item::book_id> book_ids,
                                        const size_t                        page,
                                        const std::span<const export_format> offered_formats,
                                        const bool                          include_opensearch_total)
    {
        const size_t total  = book_ids.size();
        const auto   bounds = compute_page_bounds(total, page);
        const size_t start  = bounds.start;
        const size_t end    = bounds.end;

        std::string out;
        out.reserve(4096 + (end > start ? (end - start) * 768 : 0));

        const std::string self_href = page > 1 ? page_href(base_href, page) : std::string{base_href};
        append_feed_header(out, feed_id, title, snap.updated_iso, self_href, mime_acq, include_opensearch_total);

        if (include_opensearch_total)
        {
            out.append(std::format("  <opensearch:totalResults>{}</opensearch:totalResults>\n", total));
            out.append(std::format("  <opensearch:startIndex>{}</opensearch:startIndex>\n", start + 1));
            out.append(std::format("  <opensearch:itemsPerPage>{}</opensearch:itemsPerPage>\n", opds_page_size));
        }

        if (bounds.has_prev)
        {
            out.append(std::format("  <link rel=\"previous\" href=\"{}\" type=\"{}\"/>\n",
                                   xml_escape_strict(page_href(base_href, page - 1)),
                                   mime_acq));
        }
        if (bounds.has_next)
        {
            out.append(std::format("  <link rel=\"next\" href=\"{}\" type=\"{}\"/>\n",
                                   xml_escape_strict(page_href(base_href, page + 1)),
                                   mime_acq));
        }

        if (snap.collection)
        {
            for (size_t i = start; i < end; ++i)
            {
                const auto bit = snap.collection->data.find(book_ids[i]);
                if (bit == snap.collection->data.end()) continue;
                const auto& book = bit->second;

                out.append("  <entry>\n");
                out.append(std::format("    <id>urn:litrealm:book:{}</id>\n", book.unique_id));
                out.append("    <title>");
                out.append(xml_escape_strict(book.title));
                out.append("</title>\n");

                for (const auto& author : book.authors)
                {
                    if (const auto full = author.full_name(); !full.empty())
                    {
                        out.append("    <author><name>");
                        out.append(xml_escape_strict(full));
                        out.append("</name></author>\n");
                    }
                }

                if (book.date.is_valid())
                {
                    const auto ymd = book.date.get();
                    out.append(std::format("    <updated>{:04}-{:02}-{:02}T00:00:00Z</updated>\n",
                                           static_cast<int>(ymd.year()),
                                           static_cast<unsigned>(ymd.month()),
                                           static_cast<unsigned>(ymd.day())));
                    out.append(std::format("    <dc:issued>{:04}</dc:issued>\n", static_cast<int>(ymd.year())));
                }
                else
                {
                    out.append("    <updated>");
                    out.append(xml_escape_strict(snap.updated_iso));
                    out.append("</updated>\n");
                }

                if (!book.lang.empty())
                {
                    out.append("    <dc:language>");
                    out.append(xml_escape_strict(book.lang));
                    out.append("</dc:language>\n");
                }

                for (const auto& g : book.genres)
                {
                    out.append("    <category term=\"");
                    out.append(xml_escape_strict(g));
                    out.append("\" label=\"");
                    out.append(xml_escape_strict(genre_label_utf8(snap, g)));
                    out.append("\"/>\n");
                }

                std::string summary;
                if (!book.series.name.empty())
                {
                    summary = book.series.num_in_series > 0
                                  ? std::format("Series: {} #{}", book.series.name, book.series.num_in_series)
                                  : std::format("Series: {}", book.series.name);
                }
                if (!summary.empty())
                {
                    out.append("    <summary type=\"text\">");
                    out.append(xml_escape_strict(summary));
                    out.append("</summary>\n");
                }

                // Emit cover links ONLY for FB2/FB2.ZIP books. The cover MIME is detected on delivery.
                if (book_supports_cover(book))
                {
                    out.append(std::format(
                        "    <link rel=\"http://opds-spec.org/image\" href=\"/opds/cover/{}\"/>\n",
                        book.unique_id));
                    out.append(std::format(
                        "    <link rel=\"http://opds-spec.org/image/thumbnail\" href=\"/opds/cover/{}\"/>\n",
                        book.unique_id));
                }

                // Emit deduplicated, compatibility-filtered acquisition links.
                // Deduplicate by export_format (not raw MIME) so EPUB 3 and KEPUB 3 can both be offered side by side.
                const std::string          native_ext = normalized_ext_lower(book);
                std::vector<export_format> emitted_formats;
                bool                       emitted_any = false;

                auto try_emit = [&](const export_format fmt)
                {
                    if (classify_export(book, fmt) == export_compatibility::unsupported)
                    {
                        return;
                    }
                    // Avoid duplicate acquisition links for native .epub or .fb2.zip when both original and target are enabled.
                    if (fmt != export_format::original)
                    {
                        if ((native_ext == "epub" && (fmt == export_format::epub2 || fmt == export_format::epub3))
                            || (native_ext == "fb2.zip" && fmt == export_format::fb2_zip))
                        {
                            if (std::ranges::find(offered_formats, export_format::original) != offered_formats.end())
                            {
                                return;
                            }
                        }
                    }

                    if (std::ranges::find(emitted_formats, fmt) != emitted_formats.end())
                    {
                        return;
                    }
                    emitted_formats.push_back(fmt);
                    emitted_any = true;

                    const std::string mime = resolve_download_mime(book, fmt);
                    out.append(std::format(
                        "    <link rel=\"http://opds-spec.org/acquisition\" href=\"/opds/download/{}/{}\" type=\"{}\" title=\"{}\"/>\n",
                        book.unique_id,
                        percent_encode_segment(export_format_key(fmt)),
                        xml_escape_strict(mime),
                        xml_escape_strict(opds_format_title(fmt))));
                };

                for (const auto fmt : offered_formats)
                {
                    try_emit(fmt);
                }
                if (!emitted_any)
                {
                    // Always guarantee at least Original download for non-FB2 books (e.g. PDF/DJVU).
                    try_emit(export_format::original);
                }

                out.append("  </entry>\n");
            }
        }

        out.append("</feed>\n");
        return out;
    }
}
