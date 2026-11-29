#include "pch.hpp"

#include "books_cover.hpp"

#include "inpx/book_source.hpp"
#include "inpx/zip_reader.hpp"

#include <wx/base64.h>

namespace litrealm
{
    namespace
    {
        constexpr size_t max_cover_bytes   = 16 * 1024 * 1024;
        constexpr size_t max_encoded_bytes = 32 * 1024 * 1024;

        struct binary_ref
        {
            std::string_view id;
            std::string_view content_type;
            std::string_view content;
        };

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
                if (std::tolower(static_cast<unsigned char>(lhs[i])) != std::tolower(static_cast<unsigned char>(rhs[i])))
                {
                    return false;
                }
            }

            return true;
        }

        size_t find_ci(std::string_view text, std::string_view needle, size_t start = 0)
        {
            if (needle.empty())
            {
                return start;
            }

            for (size_t pos = text.find(needle.front(), start); pos != std::string_view::npos; pos = text.find(needle.front(), pos + 1))
            {
                if (pos + needle.size() > text.size())
                {
                    return std::string_view::npos;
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

                const auto close = find_ci(data, "</binary", tag_end + 1);

                if (close == std::string_view::npos)
                {
                    break;
                }

                auto content = data.substr(tag_end + 1, close - tag_end - 1);

                if (content.starts_with("<![CDATA["))
                {
                    content.remove_prefix(9);
                }

                if (content.ends_with("]]>"))
                {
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

                    return href;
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
                return std::unexpected{std::string{"cover image is empty"}};
            }

            if (binary.content.size() > max_encoded_bytes || wxBase64DecodedSize(binary.content.size()) > max_cover_bytes)
            {
                return std::unexpected{std::string{"cover image is too large"}};
            }

            const wxMemoryBuffer buffer =
                wxBase64Decode(binary.content.data(), binary.content.size(), wxBase64DecodeMode_SkipWS);

            if (buffer.IsEmpty())
            {
                return std::unexpected{std::string{"can not decode cover image"}};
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
                if (name.ends_with(".fb2"))
                {
                    return reader.read_member(name);
                }
            }

            return std::unexpected{std::string{"archive has no fb2 member"}};
        }

        std::expected<std::vector<std::byte>, std::string> extract_from_fb2(std::string_view data)
        {
            if (data.empty())
            {
                return std::unexpected{std::string{"FB2 is empty"}};
            }

            const auto binaries = find_binaries(data);
            const auto href     = find_cover_href(data);

            std::string cover_error;
            std::string fallback_error;

            if (!href.empty())
            {
                for (const auto& binary : binaries)
                {
                    if (binary.id != href)
                    {
                        continue;
                    }

                    if (auto cover = decode_binary(binary); cover)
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

            for (const auto& binary : binaries)
            {
                if (binary.id == href)
                {
                    continue;
                }

                if (is_image_type(binary.content_type) || looks_like_image_id(binary.id))
                {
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
    }

    std::expected<std::vector<std::byte>, std::string> extract_cover(const book_collection& collection, const book_item& book)
    {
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

        zip_reader reader;

        if (const auto opened = reader.open(*archive_path); !opened)
        {
            return std::unexpected{opened.error()};
        }

        auto data = reader.read_member(*member);

        if (!data)
        {
            return std::unexpected{std::format("{}: {}", archive_path->string(), data.error())};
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

        return extract_from_fb2(std::string_view{reinterpret_cast<const char*>(data->data()), data->size()});
    }
}
