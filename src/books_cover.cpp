#include "pch.hpp"

#include "books_cover.hpp"

#include "inpx/book_source.hpp"
#include "inpx/zip_reader.hpp"

#include <wx/base64.h>
#include <wx/strconv.h>

namespace litrealm
{
    namespace
    {
        constexpr size_t max_cover_bytes      = 16 * 1024 * 1024;
        constexpr size_t max_encoded_bytes    = 32 * 1024 * 1024;
        constexpr size_t max_annotation_bytes = 64 * 1024;

        struct binary_ref
        {
            std::string_view id;
            std::string_view content_type;
            std::string_view content;
        };

        constexpr char to_ascii_lower(const unsigned char c) noexcept
        {
            return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
        }

        constexpr char to_ascii_upper(const unsigned char c) noexcept
        {
            return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : static_cast<char>(c);
        }

        bool is_space(const char c)
        {
            return c == ' ' || c == '\t' || c == '\r' || c == '\n';
        }

        bool ascii_equal_ci(std::string_view lhs, std::string_view rhs)
        {
            if (lhs.size() != rhs.size())
            {
                return false;
            }

            for (size_t i = 0; i < lhs.size(); ++i)
            {
                if (to_ascii_lower(static_cast<unsigned char>(lhs[i])) != to_ascii_lower(static_cast<unsigned char>(rhs[i])))
                {
                    return false;
                }
            }

            return true;
        }

        bool ends_with_ascii_ci(std::string_view text, std::string_view suffix)
        {
            return text.size() >= suffix.size() && ascii_equal_ci(text.substr(text.size() - suffix.size()), suffix);
        }

        bool is_fb2_book(const book_item& book)
        {
            std::string_view ext = book.file.ext;
            while (!ext.empty() && ext.front() == '.')
            {
                ext.remove_prefix(1);
            }

            if (ext.empty() || ascii_equal_ci(ext, "fb2") || ascii_equal_ci(ext, "fb2.zip"))
            {
                return true;
            }

            return ascii_equal_ci(ext, "zip") && ends_with_ascii_ci(book.file.name, ".fb2");
        }

        size_t find_ci(std::string_view text, std::string_view needle, size_t start = 0)
        {
            if (needle.empty())
            {
                return start;
            }

            const char first_lo = to_ascii_lower(static_cast<unsigned char>(needle.front()));
            const char first_hi = to_ascii_upper(static_cast<unsigned char>(needle.front()));

            for (size_t pos = start; pos + needle.size() <= text.size(); ++pos)
            {
                const char c = text[pos];

                if (c != first_lo && c != first_hi)
                {
                    continue;
                }

                if (ascii_equal_ci(text.substr(pos, needle.size()), needle))
                {
                    return pos;
                }
            }

            return std::string_view::npos;
        }

        bool is_tag_boundary(const char c)
        {
            return is_space(c) || c == '/' || c == '>';
        }

        size_t find_tag_end(std::string_view text, size_t start)
        {
            char quote{};

            for (size_t pos = start; pos < text.size(); ++pos)
            {
                const char c = text[pos];

                if (quote != 0)
                {
                    if (c == quote)
                    {
                        quote = 0;
                    }

                    continue;
                }

                if (c == '"' || c == '\'')
                {
                    quote = c;
                }
                else if (c == '>')
                {
                    return pos;
                }
            }

            return std::string_view::npos;
        }

        bool is_self_closing(std::string_view tag_body)
        {
            for (auto it = tag_body.rbegin(); it != tag_body.rend(); ++it)
            {
                if (!is_space(*it))
                {
                    return *it == '/';
                }
            }

            return false;
        }

        std::string_view attribute(std::string_view tag_body, std::string_view wanted)
        {
            for (size_t pos = 0; pos < tag_body.size();)
            {
                while (pos < tag_body.size() && is_space(tag_body[pos]))
                {
                    ++pos;
                }

                if (pos >= tag_body.size() || tag_body[pos] == '/' || tag_body[pos] == '>')
                {
                    break;
                }

                const size_t name_start = pos;

                while (pos < tag_body.size() && !is_space(tag_body[pos]) && tag_body[pos] != '=' && tag_body[pos] != '/'
                       && tag_body[pos] != '>')
                {
                    ++pos;
                }

                auto name = tag_body.substr(name_start, pos - name_start);

                while (pos < tag_body.size() && is_space(tag_body[pos]))
                {
                    ++pos;
                }

                if (pos >= tag_body.size() || tag_body[pos] != '=')
                {
                    continue;
                }

                ++pos;

                while (pos < tag_body.size() && is_space(tag_body[pos]))
                {
                    ++pos;
                }

                char quote = 0;

                if (pos < tag_body.size() && (tag_body[pos] == '"' || tag_body[pos] == '\''))
                {
                    quote = tag_body[pos++];
                }

                const size_t value_start = pos;

                if (quote != 0)
                {
                    while (pos < tag_body.size() && tag_body[pos] != quote)
                    {
                        ++pos;
                    }
                }
                else
                {
                    while (pos < tag_body.size() && !is_space(tag_body[pos]) && tag_body[pos] != '/' && tag_body[pos] != '>')
                    {
                        ++pos;
                    }
                }

                const auto value = tag_body.substr(value_start, pos - value_start);

                if (const auto colon = name.rfind(':'); colon != std::string_view::npos)
                {
                    name = name.substr(colon + 1);
                }

                if (ascii_equal_ci(name, wanted))
                {
                    return value;
                }

                if (quote != 0 && pos < tag_body.size())
                {
                    ++pos;
                }
            }

            return {};
        }

        std::vector<binary_ref> find_binaries(std::string_view data)
        {
            std::vector<binary_ref> result;

            for (size_t pos = 0; pos < data.size();)
            {
                const auto tag = find_ci(data, "<binary", pos);

                if (tag == std::string_view::npos)
                {
                    break;
                }

                const size_t name_end = tag + 7;

                if (name_end >= data.size() || !is_tag_boundary(data[name_end]))
                {
                    pos = name_end;
                    continue;
                }

                const auto tag_end = find_tag_end(data, name_end);

                if (tag_end == std::string_view::npos)
                {
                    break;
                }

                const auto body = data.substr(name_end, tag_end - name_end);

                if (is_self_closing(body))
                {
                    pos = tag_end + 1;
                    continue;
                }

                auto close = find_ci(data, "</binary", tag_end + 1);

                while (close != std::string_view::npos)
                {
                    const size_t close_end = close + 8;

                    if (close_end < data.size() && is_tag_boundary(data[close_end]))
                    {
                        break;
                    }

                    close = find_ci(data, "</binary", close_end);
                }

                if (close == std::string_view::npos)
                {
                    break;
                }

                auto content = data.substr(tag_end + 1, close - tag_end - 1);

                while (!content.empty() && is_space(content.front()))
                {
                    content.remove_prefix(1);
                }

                while (!content.empty() && is_space(content.back()))
                {
                    content.remove_suffix(1);
                }

                if (content.starts_with("<![CDATA[") && content.ends_with("]]>"))
                {
                    content.remove_prefix(9);
                    content.remove_suffix(3);
                }

                result.push_back(binary_ref{
                    .id           = attribute(body, "id"),
                    .content_type = attribute(body, "content-type"),
                    .content      = content,
                });

                pos = close + 8;
            }

            return result;
        }

        std::string_view find_cover_href(std::string_view data)
        {
            auto coverpage = find_ci(data, "<coverpage");

            while (coverpage != std::string_view::npos)
            {
                const size_t name_end = coverpage + 10;

                if (name_end < data.size() && is_tag_boundary(data[name_end]))
                {
                    break;
                }

                coverpage = find_ci(data, "<coverpage", coverpage + 1);
            }

            if (coverpage == std::string_view::npos)
            {
                return {};
            }

            const size_t name_end = coverpage + 10;
            const auto   tag_end  = find_tag_end(data, name_end);

            if (tag_end == std::string_view::npos || is_self_closing(data.substr(name_end, tag_end - name_end)))
            {
                return {};
            }

            const auto close = find_ci(data, "</coverpage", tag_end + 1);
            const auto end   = close == std::string_view::npos ? data.size() : close;

            auto image = find_ci(data, "<image", tag_end + 1);

            while (image != std::string_view::npos && image < end)
            {
                const size_t image_name_end = image + 6;

                if (image_name_end < data.size() && is_tag_boundary(data[image_name_end]))
                {
                    const auto image_end = find_tag_end(data, image_name_end);

                    if (image_end == std::string_view::npos || image_end > end)
                    {
                        return {};
                    }

                    auto href = attribute(data.substr(image_name_end, image_end - image_name_end), "href");

                    if (href.starts_with("#"))
                    {
                        href.remove_prefix(1);
                    }

                    if (!href.empty())
                    {
                        return href;
                    }

                    image = find_ci(data, "<image", image_end + 1);
                    continue;
                }

                image = find_ci(data, "<image", image + 1);
            }

            return {};
        }

        bool is_image_type(std::string_view content_type)
        {
            return content_type.size() >= 6 && ascii_equal_ci(content_type.substr(0, 6), "image/");
        }

        bool looks_like_image_id(std::string_view id)
        {
            constexpr std::array<std::string_view, 5> suffixes{".jpg", ".jpeg", ".png", ".gif", ".webp"};

            return std::ranges::any_of(suffixes, [id](std::string_view suffix)
            {
                return id.size() >= suffix.size() && ascii_equal_ci(id.substr(id.size() - suffix.size()), suffix);
            });
        }

        std::expected<std::vector<std::byte>, std::string> decode_binary(const binary_ref& binary)
        {
            if (binary.content.empty())
            {
                return std::unexpected{to_utf8(_("cover image is empty"))};
            }

            if (binary.content.size() > max_encoded_bytes)
            {
                return std::unexpected{to_utf8(_("cover image is too large"))};
            }

            const wxMemoryBuffer buffer =
                wxBase64Decode(binary.content.data(), binary.content.size(), wxBase64DecodeMode_SkipWS);

            if (buffer.IsEmpty())
            {
                return std::unexpected{to_utf8(_("can not decode cover image"))};
            }

            if (buffer.GetDataLen() > max_cover_bytes)
            {
                return std::unexpected{to_utf8(_("cover image is too large"))};
            }

            std::vector<std::byte> result(buffer.GetDataLen());
            std::memcpy(result.data(), buffer.GetData(), result.size());

            return result;
        }

        bool looks_like_zip(const std::vector<std::byte>& data)
        {
            static constexpr std::array<unsigned char, 4> signature{'P', 'K', 0x03, 0x04};

            return data.size() >= signature.size() && std::memcmp(data.data(), signature.data(), signature.size()) == 0;
        }

        // A fb2.zip book keeps the FB2 file inside a deflated archive of its own.
        std::expected<std::vector<std::byte>, std::string> read_fb2_from_zip(const std::vector<std::byte>& archive)
        {
            zip_reader reader;

            if (const auto opened = reader.open_memory(archive); !opened)
            {
                return std::unexpected{opened.error()};
            }

            for (const auto& name : reader.namelist())
            {
                if (ends_with_ascii_ci(name, ".fb2"))
                {
                    return reader.read_member(name);
                }
            }

            return std::unexpected{to_utf8(_("archive has no fb2 member"))};
        }

        std::expected<std::vector<std::byte>, std::string> extract_from_fb2(std::string_view       data,
                                                                            const std::atomic<bool>* cancel = nullptr)
        {
            if (data.empty())
            {
                return std::unexpected{to_utf8(_("FB2 is empty"))};
            }
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }

            const auto binaries = find_binaries(data);
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }
            const auto href     = find_cover_href(data);

            std::string cover_error;
            std::string fallback_error;

            std::optional<size_t> tried_index;

            if (!href.empty())
            {
                for (size_t i = 0; i < binaries.size(); ++i)
                {
                    if (binaries[i].id != href)
                    {
                        continue;
                    }

                    tried_index = i;

                    if (cancel && cancel->load(std::memory_order_relaxed))
                    {
                        return std::unexpected{"cancelled"};
                    }
                    if (auto cover = decode_binary(binaries[i]); cover)
                    {
                        return cover;
                    }
                    else
                    {
                        // A broken cover page does not mean the book has no other image.
                        cover_error = cover.error();
                    }

                    break;
                }
            }

            for (size_t i = 0; i < binaries.size(); ++i)
            {
                if (tried_index && *tried_index == i)
                {
                    continue;
                }

                const auto& binary = binaries[i];

                if (is_image_type(binary.content_type) || looks_like_image_id(binary.id))
                {
                    if (cancel && cancel->load(std::memory_order_relaxed))
                    {
                        return std::unexpected{"cancelled"};
                    }
                    if (auto cover = decode_binary(binary); cover)
                    {
                        return cover;
                    }
                    else if (fallback_error.empty())
                    {
                        fallback_error = cover.error();
                    }
                }
            }

            if (!cover_error.empty())
            {
                return std::unexpected{cover_error};
            }

            if (!fallback_error.empty())
            {
                return std::unexpected{fallback_error};
            }

            return std::vector<std::byte>{};
        }
        wxFontEncoding detect_xml_encoding(std::string_view data)
        {
            const auto header = data.substr(0, std::min<size_t>(data.size(), 256));
            const auto decl   = find_ci(header, "<?xml");

            if (decl == std::string_view::npos)
            {
                return wxFONTENCODING_UTF8;
            }

            const auto end = header.find("?>", decl + 5);

            if (end == std::string_view::npos)
            {
                return wxFONTENCODING_UTF8;
            }

            const auto enc = attribute(header.substr(decl + 5, end - decl - 5), "encoding");

            if (enc.empty() || ascii_equal_ci(enc, "utf-8") || ascii_equal_ci(enc, "utf8"))
            {
                return wxFONTENCODING_UTF8;
            }

            if (ascii_equal_ci(enc, "windows-1251") || ascii_equal_ci(enc, "cp1251"))
            {
                return wxFONTENCODING_CP1251;
            }

            if (ascii_equal_ci(enc, "koi8-r"))
            {
                return wxFONTENCODING_KOI8;
            }

            if (ascii_equal_ci(enc, "koi8-u"))
            {
                return wxFONTENCODING_KOI8_U;
            }

            if (ascii_equal_ci(enc, "iso-8859-1") || ascii_equal_ci(enc, "latin1"))
            {
                return wxFONTENCODING_ISO8859_1;
            }

            if (ascii_equal_ci(enc, "iso-8859-5"))
            {
                return wxFONTENCODING_ISO8859_5;
            }

            if (ascii_equal_ci(enc, "windows-1252") || ascii_equal_ci(enc, "cp1252"))
            {
                return wxFONTENCODING_CP1252;
            }

            return wxFONTENCODING_UTF8;
        }

        std::string to_utf8_from_encoding(std::string_view raw, const wxFontEncoding encoding)
        {
            if (raw.empty() || encoding == wxFONTENCODING_UTF8)
            {
                return std::string{raw};
            }

            // wxCSConv(wxFontEncoding) uses stateless built-in conversion tables (thread-safe).
            const wxCSConv conv{encoding};
            const wxString decoded{raw.data(), conv, raw.size()};

            if (decoded.empty())
            {
                return std::string{raw};
            }

            return to_utf8(decoded);
        }

        void append_utf8_codepoint(std::string& out, const uint32_t cp)
        {
            if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            {
                return;
            }

            std::array<utf8proc_uint8_t, 4> encoded;
            const auto                      len = utf8proc_encode_char(static_cast<utf8proc_int32_t>(cp), encoded.data());

            if (len > 0)
            {
                out.append(reinterpret_cast<const char*>(encoded.data()), static_cast<size_t>(len));
            }
        }

        std::string decode_xml_entities(std::string_view text)
        {
            std::string out;
            out.reserve(text.size());

            for (size_t i = 0; i < text.size();)
            {
                if (text[i] != '&')
                {
                    out.push_back(text[i++]);
                    continue;
                }

                const auto semi = text.find(';', i + 1);

                if (semi == std::string_view::npos || semi - i > 12)
                {
                    out.push_back(text[i++]);
                    continue;
                }

                const auto entity = text.substr(i + 1, semi - i - 1);

                if (entity == "amp")
                {
                    out.push_back('&');
                }
                else if (entity == "lt")
                {
                    out.push_back('<');
                }
                else if (entity == "gt")
                {
                    out.push_back('>');
                }
                else if (entity == "quot")
                {
                    out.push_back('"');
                }
                else if (entity == "apos")
                {
                    out.push_back('\'');
                }
                else if (entity == "nbsp")
                {
                    out.push_back(' ');
                }
                else if (entity.size() >= 2 && entity[0] == '#')
                {
                    uint32_t cp{};
                    bool     ok = false;

                    if ((entity[1] == 'x' || entity[1] == 'X') && entity.size() >= 3)
                    {
                        const auto res = std::from_chars(entity.data() + 2, entity.data() + entity.size(), cp, 16);
                        ok             = res.ec == std::errc{} && res.ptr == entity.data() + entity.size();
                    }
                    else
                    {
                        const auto res = std::from_chars(entity.data() + 1, entity.data() + entity.size(), cp, 10);
                        ok             = res.ec == std::errc{} && res.ptr == entity.data() + entity.size();
                    }

                    if (ok)
                    {
                        append_utf8_codepoint(out, cp);
                    }
                    else
                    {
                        out.append(text.substr(i, semi - i + 1));
                    }
                }
                else
                {
                    out.append(text.substr(i, semi - i + 1));
                }

                i = semi + 1;
            }

            return out;
        }

        void append_html_escaped(std::string& out, std::string_view text)
        {
            for (const char c : text)
            {
                switch (c)
                {
                case '&':
                    out.append("&amp;");
                    break;
                case '<':
                    out.append("&lt;");
                    break;
                case '>':
                    out.append("&gt;");
                    break;
                case '"':
                    out.append("&quot;");
                    break;
                case '\'':
                    out.append("&#39;");
                    break;
                default:
                    out.push_back(c);
                    break;
                }
            }
        }

        std::string extract_annotation_html(std::string_view data)
        {
            // Scope search to <title-info> if present to avoid picking up <src-title-info> or body tags.
            std::string_view scope = data;
            auto             ti    = find_ci(data, "<title-info");

            while (ti != std::string_view::npos)
            {
                const size_t name_end = ti + 11;
                if (name_end < data.size() && is_tag_boundary(data[name_end]))
                {
                    break;
                }
                ti = find_ci(data, "<title-info", name_end);
            }

            if (ti != std::string_view::npos)
            {
                const auto ti_end   = find_tag_end(data, ti + 11);
                const auto ti_close = ti_end != std::string_view::npos ? find_ci(data, "</title-info", ti_end + 1) : std::string_view::npos;

                if (ti_end != std::string_view::npos)
                {
                    const size_t end = ti_close == std::string_view::npos ? data.size() : ti_close;
                    scope            = data.substr(ti_end + 1, end - ti_end - 1);
                }
            }

            auto open = find_ci(scope, "<annotation");

            while (open != std::string_view::npos)
            {
                const size_t name_end = open + 11;

                if (name_end < scope.size() && is_tag_boundary(scope[name_end]))
                {
                    break;
                }

                open = find_ci(scope, "<annotation", name_end);
            }

            if (open == std::string_view::npos)
            {
                return {};
            }

            const auto tag_end = find_tag_end(scope, open + 11);

            if (tag_end == std::string_view::npos || is_self_closing(scope.substr(open + 11, tag_end - open - 11)))
            {
                return {};
            }

            const auto close = find_ci(scope, "</annotation", tag_end + 1);

            if (close == std::string_view::npos || close <= tag_end + 1)
            {
                return {};
            }

            auto raw = scope.substr(tag_end + 1, std::min<size_t>(close - tag_end - 1, max_annotation_bytes));

            const wxFontEncoding encoding = detect_xml_encoding(data);
            const std::string    utf8     = to_utf8_from_encoding(raw, encoding);

            std::string html;
            html.reserve(utf8.size() + 64);

            bool has_text = false;

            for (size_t pos = 0; pos < utf8.size();)
            {
                const auto lt = utf8.find('<', pos);
                const auto text_chunk =
                    std::string_view{utf8}.substr(pos, lt == std::string_view::npos ? utf8.size() - pos : lt - pos);

                if (!text_chunk.empty())
                {
                    const std::string decoded = decode_xml_entities(text_chunk);

                    for (const char c : decoded)
                    {
                        if (!is_space(c))
                        {
                            has_text = true;
                            break;
                        }
                    }

                    append_html_escaped(html, decoded);
                }

                if (lt == std::string_view::npos)
                {
                    break;
                }

                const auto gt = find_tag_end(utf8, lt + 1);

                if (gt == std::string_view::npos)
                {
                    break;
                }

                std::string_view tag_content = std::string_view{utf8}.substr(lt + 1, gt - lt - 1);
                pos                          = gt + 1;

                while (!tag_content.empty() && is_space(tag_content.front()))
                {
                    tag_content.remove_prefix(1);
                }

                const bool closing = !tag_content.empty() && tag_content.front() == '/';

                if (closing)
                {
                    tag_content.remove_prefix(1);
                }

                const bool self_closing = !closing && is_self_closing(tag_content);

                size_t name_len = 0;
                while (name_len < tag_content.size() && !is_tag_boundary(tag_content[name_len]))
                {
                    ++name_len;
                }

                const std::string_view name = tag_content.substr(0, name_len);

                if (ascii_equal_ci(name, "empty-line"))
                {
                    if (!closing)
                    {
                        html.append("<br>");
                    }
                }
                else if (self_closing)
                {
                    continue;
                }
                else if (ascii_equal_ci(name, "p") || ascii_equal_ci(name, "stanza"))
                {
                    html.append(closing ? "</p>" : "<p>");
                }
                else if (ascii_equal_ci(name, "strong"))
                {
                    html.append(closing ? "</b>" : "<b>");
                }
                else if (ascii_equal_ci(name, "emphasis"))
                {
                    html.append(closing ? "</i>" : "<i>");
                }
                else if (ascii_equal_ci(name, "subtitle"))
                {
                    html.append(closing ? "</b></p>" : "<p><b>");
                }
                else if (ascii_equal_ci(name, "cite") || ascii_equal_ci(name, "poem"))
                {
                    html.append(closing ? "</blockquote>" : "<blockquote>");
                }
                else if (ascii_equal_ci(name, "v"))
                {
                    if (closing)
                    {
                        html.append("<br>");
                    }
                }
            }

            return has_text ? html : std::string{};
        }

        std::expected<book_preview, std::string> extract_preview_from_fb2(std::string_view data, const std::atomic<bool>* cancel)
        {
            if (data.empty())
            {
                return std::unexpected{to_utf8(_("FB2 is empty"))};
            }

            book_preview preview;
            preview.annotation_html = extract_annotation_html(data);
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }

            auto cover = extract_from_fb2(data, cancel);

            if (cover)
            {
                preview.cover_bytes = std::move(*cover);
            }
            else
            {
                preview.cover_error = std::move(cover.error());
            }

            return preview;
        }
        std::expected<std::vector<std::byte>, std::string> read_fb2_bytes(const book_collection& collection,
                                                                          const book_item&       book,
                                                                          export_archive_cache*  archive_cache,
                                                                          const std::atomic<bool>* cancel)
        {
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }
            const auto archive_path = book_archive_path(collection, book);

            if (!archive_path)
            {
                return std::unexpected{archive_path.error()};
            }

            const auto member = book_member_name(book);

            if (!member)
            {
                return std::unexpected{member.error()};
            }

            std::expected<std::vector<std::byte>, std::string> data = std::unexpected{"uninitialized"};

            if (archive_cache)
            {
                if (archive_cache->archive_path != *archive_path)
                {
                    if (const auto opened = archive_cache->reader.open(*archive_path); !opened)
                    {
                        archive_cache->clear();
                        return std::unexpected{opened.error()};
                    }
                    archive_cache->archive_path = *archive_path;
                }
                data = archive_cache->reader.read_member(*member);
            }
            else
            {
                zip_reader reader;

                if (const auto opened = reader.open(*archive_path); !opened)
                {
                    return std::unexpected{opened.error()};
                }

                data = reader.read_member(*member);
            }

            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }
            if (!data)
            {
                return std::unexpected{std::format("{}: {}", path_to_utf8(*archive_path), data.error())};
            }

            if (looks_like_zip(*data))
            {
                auto fb2 = read_fb2_from_zip(*data);

                if (!fb2)
                {
                    return std::unexpected{std::format("{}: {}", member->c_str(), fb2.error())};
                }

                data = std::move(*fb2);
            }

            return data;
        }
    }

    std::expected<book_preview, std::string> extract_preview(const book_collection& collection,
                                                             const book_item&       book,
                                                             export_archive_cache*  archive_cache,
                                                             const std::atomic<bool>* cancel)
    {
        if (!is_fb2_book(book))
        {
            return book_preview{};
        }

        auto data = read_fb2_bytes(collection, book, archive_cache, cancel);

        if (!data)
        {
            return std::unexpected{data.error()};
        }

        return extract_preview_from_fb2(std::string_view{reinterpret_cast<const char*>(data->data()), data->size()}, cancel);
    }

    std::expected<std::vector<std::byte>, std::string> extract_cover(const book_collection& collection,
                                                                     const book_item&       book,
                                                                     export_archive_cache*  archive_cache,
                                                                     const std::atomic<bool>* cancel)
    {
        if (!is_fb2_book(book))
        {
            return std::vector<std::byte>{};
        }

        auto data = read_fb2_bytes(collection, book, archive_cache, cancel);

        if (!data)
        {
            return std::unexpected{data.error()};
        }

        return extract_from_fb2(std::string_view{reinterpret_cast<const char*>(data->data()), data->size()}, cancel);
    }
}
