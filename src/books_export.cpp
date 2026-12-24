#include "pch.hpp"

#include "books_export.hpp"

#include "convert/epub_writer.hpp"
#include "convert/fb2_parser.hpp"
#include "convert/text_writer.hpp"
#include "convert/zip_writer.hpp"
#include "fs_atomic.hpp"
#include "inpx/book_source.hpp"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif
#include <atomic>
#include <cerrno>
#include <climits>

namespace litrealm
{
    namespace
    {
        constexpr size_t max_filename_codepoints = 120;
        constexpr size_t max_filename_bytes      = 200;
        constexpr size_t max_extension_bytes     = 32;
        constexpr size_t max_path_segments       = 8;
        constexpr size_t max_relative_path_bytes = 400;

        constexpr char to_ascii_upper(const unsigned char c) noexcept
        {
            return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : static_cast<char>(c);
        }

        constexpr char to_ascii_lower(const unsigned char c) noexcept
        {
            return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
        }

        constexpr std::array<export_format_info, 8> format_infos{{
            {export_format::original, "original", "", wxTRANSLATE("Original format")},
            {export_format::fb2_zip, "fb2.zip", "fb2.zip", wxTRANSLATE("FB2.ZIP")},
            {export_format::epub2, "epub2", "epub", wxTRANSLATE("EPUB 2")},
            {export_format::epub3, "epub3", "epub", wxTRANSLATE("EPUB 3 (Recommended / Send to Kindle)")},
            {export_format::kepub2, "kepub", "kepub.epub", wxTRANSLATE("KEPUB (Kobo EPUB 2)")},
            {export_format::kepub3, "kepub3", "kepub.epub", wxTRANSLATE("KEPUB 3 (Kobo EPUB 3)")},
            {export_format::txt, "txt", "txt", wxTRANSLATE("TXT (UTF-8)")},
            {export_format::markdown, "md", "md", wxTRANSLATE("Markdown (.md)")},
        }};

        bool ascii_equal_ci(const std::string_view lhs, const std::string_view rhs) noexcept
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

        std::string ascii_lower(std::string_view text)
        {
            std::string out;
            out.reserve(text.size());
            for (const unsigned char c : text)
            {
                out.push_back(to_ascii_lower(c));
            }
            return out;
        }

        bool ends_with_ascii_ci(std::string_view text, std::string_view suffix)
        {
            if (text.size() < suffix.size())
            {
                return false;
            }
            const auto tail = text.substr(text.size() - suffix.size());
            for (size_t i = 0; i < suffix.size(); ++i)
            {
                if (to_ascii_lower(static_cast<unsigned char>(tail[i])) != to_ascii_lower(static_cast<unsigned char>(suffix[i])))
                {
                    return false;
                }
            }
            return true;
        }

        std::string normalized_source_ext(const book_item& book)
        {
            std::string_view ext = book.file.ext;
            while (!ext.empty() && ext.front() == '.')
            {
                ext.remove_prefix(1);
            }
            while (!ext.empty() && ext.back() == '.')
            {
                ext.remove_suffix(1);
            }

            if (ext.empty())
            {
                return "fb2";
            }

            std::string lower = ascii_lower(ext);
            if (lower == "zip" && ends_with_ascii_ci(book.file.name, ".fb2"))
            {
                return "fb2.zip";
            }
            if (lower == "epub" && ends_with_ascii_ci(book.file.name, ".kepub"))
            {
                return "kepub.epub";
            }

            return lower;
        }

        const export_format_info& format_info_of(const export_format format) noexcept
        {
            for (const auto& info : format_infos)
            {
                if (info.format == format)
                {
                    return info;
                }
            }
            return format_infos.front();
        }

        std::string unsupported_conversion_error(const book_item& book, const export_format format)
        {
            const auto  src_ext = normalized_source_ext(book);
            const auto& info    = format_info_of(format);
            return to_utf8(wxString::Format(_("converting from .%s to %s is not supported"),
                                            wxString::FromUTF8(src_ext.data(), src_ext.size()),
                                            wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size()))));
        }

        convert::fb2_fallback_metadata make_fallback_metadata(const book_item& book)
        {
            convert::fb2_fallback_metadata fb;
            fb.title = book.title;
            for (const auto& author : book.authors)
            {
                if (auto name = author.full_name(); !name.empty())
                {
                    fb.authors.push_back(std::move(name));
                }
            }
            fb.genres = book.genres;
            fb.series = book.series.name;
            if (!book.series.name.empty() && book.series.num_in_series > 0)
            {
                fb.series_index = std::to_string(book.series.num_in_series);
            }
            if (book.date.is_valid())
            {
                const auto ymd = book.date.get();
                fb.date        = std::format("{:04}-{:02}-{:02}",
                                      static_cast<int>(ymd.year()),
                                      static_cast<unsigned>(ymd.month()),
                                      static_cast<unsigned>(ymd.day()));
            }
            fb.lang = book.lang;
            fb.id   = std::format("urn:litrealm:book:{}", book.unique_id);
            return fb;
        }

        constexpr std::array<filename_variable, 9> variables{{
            // TRANSLATORS: Descriptions of the file name template variables shown in the Settings dialog.
            {"{author}", wxTRANSLATE("First author: last, first, and middle name")},
            {"{authors}", wxTRANSLATE("All authors separated by a comma")},
            {"{title}", wxTRANSLATE("Book title")},
            {"{series}", wxTRANSLATE("Series name")},
            {"{serno}", wxTRANSLATE("Number in the series")},
            {"{libid}", wxTRANSLATE("Library book id (recommended for unique file names)")},
            {"{year}", wxTRANSLATE("Publication year")},
            {"{lang}", wxTRANSLATE("Language code")},
            {"{genre}", wxTRANSLATE("First genre code")},
        }};

        struct parsed_var
        {
            std::string_view base;      // e.g. "{serno}"
            unsigned         pad_width; // 0 if unpadded, 2..6 for {serno:0N}
        };

        std::optional<parsed_var> parse_variable_token(std::string_view token)
        {
            if (token.size() < 3 || token.front() != '{' || token.back() != '}')
            {
                return std::nullopt;
            }

            // Support `{serno:02}` .. `{serno:06}`.
            if (token.size() == 10 && token.starts_with("{serno:0") && token[9] == '}' && token[8] >= '2' && token[8] <= '6')
            {
                return parsed_var{"{serno}", static_cast<unsigned>(token[8] - '0')};
            }

            for (const auto& variable : variables)
            {
                if (variable.name == token)
                {
                    return parsed_var{token, 0};
                }
            }

            return std::nullopt;
        }

        // AST representation so `[...]` conditional blocks are resolved BEFORE splitting on literal `/`.
        struct template_atom
        {
            enum class kind
            {
                literal,
                path_sep,
                variable,
            };

            kind        type{kind::literal};
            std::string text;
            parsed_var  var{};
        };

        struct template_node
        {
            bool                       conditional{};
            std::vector<template_atom> atoms;
        };

        std::expected<std::vector<template_node>, std::string> parse_template_ast(std::string_view tpl)
        {
            if (tpl.empty())
            {
                return std::unexpected{to_utf8(_("filename template is empty"))};
            }

            std::vector<template_node> nodes;
            auto push_top_atom = [&](template_atom atom)
            {
                if (nodes.empty() || nodes.back().conditional)
                {
                    nodes.push_back(template_node{.conditional = false, .atoms = {}});
                }
                nodes.back().atoms.push_back(std::move(atom));
            };

            bool          in_cond = false;
            template_node cond_node{.conditional = true, .atoms = {}};
            size_t        cond_vars = 0;

            auto emit_atom = [&](template_atom atom)
            {
                if (in_cond)
                {
                    cond_node.atoms.push_back(std::move(atom));
                }
                else
                {
                    push_top_atom(std::move(atom));
                }
            };

            for (size_t pos = 0; pos < tpl.size(); ++pos)
            {
                const char c = tpl[pos];

                if (c == '[')
                {
                    if (in_cond)
                    {
                        return std::unexpected{to_utf8(_("filename template does not allow nested '[' blocks"))};
                    }
                    in_cond   = true;
                    cond_node = template_node{.conditional = true, .atoms = {}};
                    cond_vars = 0;
                    continue;
                }

                if (c == ']')
                {
                    if (!in_cond)
                    {
                        return std::unexpected{to_utf8(_("filename template has an unexpected ']'"))};
                    }
                    if (cond_vars == 0)
                    {
                        return std::unexpected{to_utf8(_("conditional '[...]' block must contain at least one variable"))};
                    }
                    nodes.push_back(std::move(cond_node));
                    in_cond = false;
                    continue;
                }

                if (c == '}')
                {
                    return std::unexpected{to_utf8(_("filename template has an unexpected '}'"))};
                }

                if (c == '{')
                {
                    const auto end = tpl.find('}', pos + 1);
                    if (end == std::string_view::npos)
                    {
                        return std::unexpected{to_utf8(_("filename template has an unclosed variable"))};
                    }
                    const std::string_view token = tpl.substr(pos, end - pos + 1);
                    const auto             pv    = parse_variable_token(token);
                    if (!pv)
                    {
                        return std::unexpected{to_utf8(wxString::Format(_("unknown filename variable: %s"),
                                                                        wxString::FromUTF8(token.data(), token.size())))};
                    }
                    emit_atom(template_atom{.type = template_atom::kind::variable, .text = {}, .var = *pv});
                    if (in_cond)
                    {
                        ++cond_vars;
                    }
                    pos = end;
                    continue;
                }

                if (c == '/' || c == '\\')
                {
                    emit_atom(template_atom{.type = template_atom::kind::path_sep, .text = {}, .var = {}});
                    continue;
                }

                // Accumulate consecutive literal characters.
                size_t start = pos;
                while (pos + 1 < tpl.size())
                {
                    const char n = tpl[pos + 1];
                    if (n == '{' || n == '}' || n == '[' || n == ']' || n == '/' || n == '\\')
                    {
                        break;
                    }
                    ++pos;
                }
                emit_atom(template_atom{
                    .type = template_atom::kind::literal,
                    .text = std::string{tpl.substr(start, pos - start + 1)},
                    .var  = {},
                });
            }

            if (in_cond)
            {
                return std::unexpected{to_utf8(_("filename template has an unclosed '[' block"))};
            }

            return nodes;
        }

        wxString error_message_to_wx(std::string_view message)
        {
#ifdef _WIN32
            if (auto utf8 = wxString::FromUTF8(message.data(), message.size()); !utf8.empty() || message.empty())
            {
                return utf8;
            }
            return wxString(message.data(), wxConvLocal, message.size());
#else
            return wxString::FromUTF8(message.data(), message.size());
#endif
        }

        int create_exclusive(const std::filesystem::path& path, int& out_error)
        {
            out_error = 0;

#ifdef _WIN32
            int fd = -1;
            out_error = ::_wsopen_s(&fd, path.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT, _SH_DENYNO, _S_IREAD | _S_IWRITE);
            return out_error == 0 ? fd : -1;
#else
            const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);

            if (fd < 0)
            {
                out_error = errno;
            }

            return fd;
#endif
        }

        bool write_all(int fd, std::span<const std::byte> data)
        {
            size_t written{};

            while (written < data.size())
            {
                const size_t remaining = data.size() - written;
#ifdef _WIN32
                const unsigned chunk  = static_cast<unsigned>(std::min<size_t>(remaining, INT_MAX));
                const int      result = _write(fd, data.data() + written, chunk);
#else
                const ssize_t result = ::write(fd, data.data() + written, remaining);
#endif
                if (result < 0)
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }
                    return false;
                }

                if (result == 0)
                {
                    return false;
                }

                written += static_cast<size_t>(result);
            }

            return true;
        }

        bool close_file(int fd)
        {
#ifdef _WIN32
            return _close(fd) == 0;
#else
            return ::close(fd) == 0;
#endif
        }

        bool is_ascii_alnum(const unsigned char c)
        {
            return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        }

        std::string first_author(const book_item& book)
        {
            return book.authors.empty() ? std::string{} : book.authors.front().full_name();
        }

        std::string all_authors(const book_item& book)
        {
            std::string result;

            for (const auto& author : book.authors)
            {
                if (!result.empty())
                {
                    result.append(", ");
                }
                result.append(author.full_name());
            }

            return result;
        }

        std::string variable_value(const book_item& book, const parsed_var var, const bool in_conditional = false)
        {
            if (var.base == "{author}")
            {
                const std::string val = first_author(book);
                return (!val.empty() || in_conditional) ? val : std::string{"Unknown author"};
            }

            if (var.base == "{authors}")
            {
                const std::string val = all_authors(book);
                return (!val.empty() || in_conditional) ? val : std::string{"Unknown author"};
            }

            if (var.base == "{title}")
            {
                return book.title;
            }

            if (var.base == "{series}")
            {
                return book.series.name;
            }

            if (var.base == "{serno}")
            {
                if (book.series.name.empty() || book.series.num_in_series == 0)
                {
                    return {};
                }
                if (var.pad_width >= 2 && var.pad_width <= 6)
                {
                    return std::format("{:0{}}", book.series.num_in_series, var.pad_width);
                }
                return std::to_string(book.series.num_in_series);
            }

            if (var.base == "{libid}")
            {
                return std::to_string(book.unique_id);
            }

            if (var.base == "{year}")
            {
                if (!book.date.is_valid())
                {
                    return {};
                }
                return std::format("{}", static_cast<int>(book.date.get().year()));
            }

            if (var.base == "{lang}")
            {
                return book.lang;
            }

            if (var.base == "{genre}")
            {
                return book.genres.empty() ? std::string{} : book.genres.front();
            }

            return {};
        }

        bool is_forbidden_filename_char(const unsigned char c)
        {
            return c < 0x20 || c == 0x7F || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' || c == '?'
                || c == '*';
        }

        bool is_reserved_windows_name(std::string_view stem)
        {
            const auto dot  = stem.find('.');
            auto       base = dot == std::string_view::npos ? stem : stem.substr(0, dot);

            while (!base.empty() && base.back() == ' ')
            {
                base.remove_suffix(1);
            }

            std::string upper;
            upper.reserve(base.size());

            for (unsigned char c : base)
            {
                upper.push_back(to_ascii_upper(c));
            }

            if (upper == "CON" || upper == "PRN" || upper == "AUX" || upper == "NUL")
            {
                return true;
            }

            if (upper.size() == 4 && (upper.starts_with("COM") || upper.starts_with("LPT")) && upper[3] >= '1' && upper[3] <= '9')
            {
                return true;
            }

            return false;
        }

        std::string sanitize_utf8(std::string_view text)
        {
            std::string out;
            out.reserve(text.size());

            auto       u8data = reinterpret_cast<const utf8proc_uint8_t*>(text.data());
            const auto size   = static_cast<utf8proc_ssize_t>(text.size());

            for (utf8proc_ssize_t pos = 0; pos < size;)
            {
                utf8proc_int32_t codepoint{-1};
                const auto       step = utf8proc_iterate(u8data + pos, size - pos, &codepoint);

                if (step <= 0 || codepoint < 0)
                {
                    out.push_back('_');
                    ++pos;
                    continue;
                }

                if (codepoint < 0x80)
                {
                    const auto c = static_cast<unsigned char>(codepoint);

                    if (is_forbidden_filename_char(c))
                    {
                        out.push_back('_');
                    }
                    else
                    {
                        out.push_back(static_cast<char>(c));
                    }
                }
                else
                {
                    out.append(text.data() + pos, static_cast<size_t>(step));
                }

                pos += step;
            }

            return out;
        }

        std::string trim_filename(std::string text)
        {
            std::string collapsed;
            collapsed.reserve(text.size());

            bool previous_space = false;

            for (const char c : text)
            {
                if (c == ' ' || c == '\t')
                {
                    if (!previous_space)
                    {
                        collapsed.push_back(' ');
                        previous_space = true;
                    }
                }
                else
                {
                    collapsed.push_back(c);
                    previous_space = false;
                }
            }

            size_t begin = 0;
            size_t end   = collapsed.size();

            while (begin < end && (collapsed[begin] == ' ' || collapsed[begin] == '.'))
            {
                ++begin;
            }

            while (end > begin && (collapsed[end - 1] == ' ' || collapsed[end - 1] == '.'))
            {
                --end;
            }

            return collapsed.substr(begin, end - begin);
        }

        std::string sanitize_stem(std::string_view text)
        {
            auto stem = trim_filename(sanitize_utf8(text));

            if (stem.empty())
            {
                return {};
            }

            if (is_reserved_windows_name(stem))
            {
                stem.insert(stem.begin(), '_');
            }

            return stem;
        }

        std::string normalize_extension(std::string_view extension)
        {
            while (!extension.empty() && extension.front() == '.')
            {
                extension.remove_prefix(1);
            }

            while (!extension.empty() && extension.back() == '.')
            {
                extension.remove_suffix(1);
            }

            if (extension.empty() || extension.size() > max_extension_bytes)
            {
                return "fb2";
            }

            std::string result{extension};

            for (unsigned char c : result)
            {
                if (!is_ascii_alnum(c) && c != '.' && c != '-' && c != '_')
                {
                    return "fb2";
                }
            }

            return result;
        }

        size_t utf8_prefix_bytes(std::string_view text, size_t max_codepoints)
        {
            auto       u8data = reinterpret_cast<const utf8proc_uint8_t*>(text.data());
            const auto size   = static_cast<utf8proc_ssize_t>(text.size());
            size_t     count{};
            size_t     pos{};

            while (pos < text.size() && count < max_codepoints)
            {
                utf8proc_int32_t codepoint{-1};
                const auto       step = utf8proc_iterate(u8data + pos, size - static_cast<utf8proc_ssize_t>(pos), &codepoint);

                if (step <= 0)
                {
                    ++pos;
                    ++count;
                    continue;
                }

                pos += static_cast<size_t>(step);
                ++count;
            }

            return pos;
        }

        void pop_back_utf8(std::string& text)
        {
            while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80)
            {
                text.pop_back();
            }

            if (!text.empty())
            {
                text.pop_back();
            }
        }

        std::string finalize_segment(std::string seg, size_t reserve_codepoints, size_t reserve_bytes, bool fallback_to_book)
        {
            if (seg.empty())
            {
                return fallback_to_book ? std::string{"book"} : std::string{};
            }

            const size_t max_cp = max_filename_codepoints > reserve_codepoints ? max_filename_codepoints - reserve_codepoints : 1;
            const size_t max_b  = max_filename_bytes > reserve_bytes ? max_filename_bytes - reserve_bytes : 1;

            seg.resize(utf8_prefix_bytes(seg, max_cp));
            seg = trim_filename(std::move(seg));

            while (!seg.empty() && seg.size() > max_b)
            {
                pop_back_utf8(seg);
                seg = trim_filename(std::move(seg));
            }

            if (seg.empty())
            {
                return fallback_to_book ? std::string{"book"} : std::string{};
            }

            if (seg == "." || seg == ".." || is_reserved_windows_name(seg))
            {
                seg.insert(seg.begin(), '_');
            }

            return seg;
        }

        std::string finalize_stem(std::string stem, size_t extension_codepoints, size_t extension_bytes)
        {
            return finalize_segment(std::move(stem), extension_codepoints + 1, extension_bytes + 1, true);
        }

        std::string_view cyrillic_to_latin(const utf8proc_int32_t cp) noexcept
        {
            switch (cp)
            {
            case 0x0410: return "A";    case 0x0430: return "a";    // А/а
            case 0x0411: return "B";    case 0x0431: return "b";    // Б/б
            case 0x0412: return "V";    case 0x0432: return "v";    // В/в
            case 0x0413: return "G";    case 0x0433: return "g";    // Г/г
            case 0x0414: return "D";    case 0x0434: return "d";    // Д/д
            case 0x0415: return "E";    case 0x0435: return "e";    // Е/е
            case 0x0401: return "Yo";   case 0x0451: return "yo";   // Ё/ё
            case 0x0416: return "Zh";   case 0x0436: return "zh";   // Ж/ж
            case 0x0417: return "Z";    case 0x0437: return "z";    // З/з
            case 0x0418: return "I";    case 0x0438: return "i";    // И/и
            case 0x0419: return "Y";    case 0x0439: return "y";    // Й/й
            case 0x041A: return "K";    case 0x043A: return "k";    // К/к
            case 0x041B: return "L";    case 0x043B: return "l";    // Л/л
            case 0x041C: return "M";    case 0x043C: return "m";    // М/м
            case 0x041D: return "N";    case 0x043D: return "n";    // Н/н
            case 0x041E: return "O";    case 0x043E: return "o";    // О/о
            case 0x041F: return "P";    case 0x043F: return "p";    // П/п
            case 0x0420: return "R";    case 0x0440: return "r";    // Р/р
            case 0x0421: return "S";    case 0x0441: return "s";    // С/с
            case 0x0422: return "T";    case 0x0442: return "t";    // Т/т
            case 0x0423: return "U";    case 0x0443: return "u";    // У/у
            case 0x0424: return "F";    case 0x0444: return "f";    // Ф/ф
            case 0x0425: return "Kh";   case 0x0445: return "kh";   // Х/х
            case 0x0426: return "Ts";   case 0x0446: return "ts";   // Ц/ц
            case 0x0427: return "Ch";   case 0x0447: return "ch";   // Ч/ч
            case 0x0428: return "Sh";   case 0x0448: return "sh";   // Ш/ш
            case 0x0429: return "Shch"; case 0x0449: return "shch"; // Щ/щ
            case 0x042A: return "";     case 0x044A: return "";     // Ъ/ъ
            case 0x042B: return "Y";    case 0x044B: return "y";    // Ы/ы
            case 0x042C: return "";     case 0x044C: return "";     // Ь/ь
            case 0x042D: return "E";    case 0x044D: return "e";    // Э/э
            case 0x042E: return "Yu";   case 0x044E: return "yu";   // Ю/ю
            case 0x042F: return "Ya";   case 0x044F: return "ya";   // Я/я
            // Ukrainian & Belarusian letters
            case 0x0404: return "Ye";   case 0x0454: return "ye";   // Є/є
            case 0x0406: return "I";    case 0x0456: return "i";    // І/і
            case 0x0407: return "Yi";   case 0x0457: return "yi";   // Ї/ї
            case 0x0490: return "G";    case 0x0491: return "g";    // Ґ/ґ
            case 0x040E: return "U";    case 0x045E: return "u";    // Ў/ў
            default: return {};
            }
        }

        // Expands template AST into path segments (preserving literal `/` boundaries, sanitizing `/` inside variables).
        std::vector<std::string> expand_template_segments(const book_item&                  book,
                                                          const std::vector<template_node>& nodes,
                                                          const bool                        transliterate)
        {
            std::vector<std::string> segments(1);

            auto append_text = [&](std::string_view value, const bool from_var)
            {
                if (value.empty())
                {
                    return;
                }
                if (from_var)
                {
                    std::string converted = transliterate ? transliterate_to_latin(value) : std::string{value};
                    // Sanitize slashes inside variable values immediately so they never split into subdirs.
                    segments.back().append(sanitize_utf8(converted));
                }
                else
                {
                    std::string converted = transliterate ? transliterate_to_latin(value) : std::string{value};
                    segments.back().append(converted);
                }
            };

            for (const auto& node : nodes)
            {
                if (node.conditional)
                {
                    bool any_non_empty = false;
                    for (const auto& atom : node.atoms)
                    {
                        if (atom.type == template_atom::kind::variable && !variable_value(book, atom.var, true).empty())
                        {
                            any_non_empty = true;
                            break;
                        }
                    }
                    if (!any_non_empty)
                    {
                        continue;
                    }
                }

                for (const auto& atom : node.atoms)
                {
                    switch (atom.type)
                    {
                    case template_atom::kind::literal:
                        append_text(atom.text, false);
                        break;
                    case template_atom::kind::path_sep:
                        segments.emplace_back();
                        break;
                    case template_atom::kind::variable:
                        append_text(variable_value(book, atom.var, node.conditional), true);
                        break;
                    }
                }
            }

            return segments;
        }

        std::expected<std::string, std::string> make_export_filename_checked(const book_item&           book,
                                                                             const export_options&      options,
                                                                             const export_compatibility compat)
        {
            std::string_view tpl = options.filename_template.empty() ? default_filename_template : options.filename_template;

            const auto ast = parse_template_ast(tpl);
            if (!ast)
            {
                return std::unexpected{ast.error()};
            }

            if (compat == export_compatibility::unsupported)
            {
                return std::unexpected{unsupported_conversion_error(book, options.format)};
            }

            const std::string extension = resolve_export_extension(book, options.format);
            const size_t      ext_cp    = book_index::codepoint_count(extension);

            auto raw_segments = expand_template_segments(book, *ast, options.transliterate);

            // Sanitize directory segments (all except last) and filename stem (last).
            std::vector<std::string> dir_segments;
            for (size_t i = 0; i + 1 < raw_segments.size(); ++i)
            {
                auto seg = finalize_segment(sanitize_stem(raw_segments[i]), 0, 0, false);
                if (!seg.empty() && dir_segments.size() + 1 < max_path_segments)
                {
                    dir_segments.push_back(std::move(seg));
                }
            }

            auto stem = sanitize_stem(raw_segments.empty() ? std::string_view{} : std::string_view{raw_segments.back()});
            if (stem.empty() && tpl != default_filename_template)
            {
                if (const auto fallback_ast = parse_template_ast(default_filename_template))
                {
                    auto fb_segs = expand_template_segments(book, *fallback_ast, options.transliterate);
                    if (!fb_segs.empty())
                    {
                        stem = sanitize_stem(fb_segs.back());
                    }
                }
            }

            stem = finalize_stem(std::move(stem), ext_cp, extension.size());
            const std::string leaf = std::format("{}.{}", stem, extension);

            // Assemble relative path while enforcing total relative path byte cap.
            std::string result;
            size_t      dir_bytes = 0;
            for (const auto& seg : dir_segments)
            {
                if (dir_bytes + seg.size() + 1 + leaf.size() > max_relative_path_bytes)
                {
                    break;
                }
                result.append(seg);
                result.push_back('/');
                dir_bytes += seg.size() + 1;
            }
            result.append(leaf);
            return result;
        }

        std::string basename_stem_for_fb2_zip(std::string_view filename)
        {
            if (const auto slash = filename.find_last_of("/\\"); slash != std::string_view::npos)
            {
                filename.remove_prefix(slash + 1);
            }
            if (ends_with_ascii_ci(filename, ".fb2.zip"))
            {
                filename.remove_suffix(8);
            }
            return filename.empty() ? std::string{"book"} : std::string{filename};
        }
    }

    std::span<const export_format_info> export_formats()
    {
        return format_infos;
    }

    export_format parse_export_format(const std::string_view key) noexcept
    {
        for (const auto& info : format_infos)
        {
            if (ascii_equal_ci(info.key, key))
            {
                return info.format;
            }
        }
        return export_format::original;
    }

    std::string_view export_format_key(const export_format format) noexcept
    {
        return format_info_of(format).key;
    }

    conflict_policy parse_conflict_policy(const std::string_view key) noexcept
    {
        if (ascii_equal_ci(key, "overwrite"))
        {
            return conflict_policy::overwrite;
        }
        if (ascii_equal_ci(key, "auto_rename") || ascii_equal_ci(key, "rename"))
        {
            return conflict_policy::auto_rename;
        }
        return conflict_policy::skip;
    }

    std::string_view conflict_policy_key(const conflict_policy policy) noexcept
    {
        switch (policy)
        {
        case conflict_policy::skip:        return "skip";
        case conflict_policy::overwrite:   return "overwrite";
        case conflict_policy::auto_rename: return "auto_rename";
        }
        return "skip";
    }

    export_compatibility classify_export(const book_item& book, const export_format format)
    {
        if (format == export_format::original)
        {
            return export_compatibility::passthrough;
        }

        const auto src = normalized_source_ext(book);

        if (src == "fb2")
        {
            return export_compatibility::convert_fb2;
        }

        if (src == "fb2.zip")
        {
            return format == export_format::fb2_zip ? export_compatibility::passthrough : export_compatibility::convert_fb2;
        }

        if (src == "epub" && (format == export_format::epub2 || format == export_format::epub3))
        {
            return export_compatibility::passthrough;
        }

        if (src == "kepub.epub" && (format == export_format::kepub2 || format == export_format::kepub3))
        {
            return export_compatibility::passthrough;
        }

        if (src == "txt" && format == export_format::txt)
        {
            return export_compatibility::passthrough;
        }

        if ((src == "md" || src == "markdown") && format == export_format::markdown)
        {
            return export_compatibility::passthrough;
        }

        return export_compatibility::unsupported;
    }

    std::string resolve_export_extension(const book_item& book, const export_format format)
    {
        if (format == export_format::original)
        {
            return normalize_extension(book.file.ext);
        }
        return std::string{format_info_of(format).extension};
    }

    std::string transliterate_to_latin(std::string_view utf8)
    {
        std::string out;
        out.reserve(utf8.size() + 16);

        auto       u8data = reinterpret_cast<const utf8proc_uint8_t*>(utf8.data());
        const auto size   = static_cast<utf8proc_ssize_t>(utf8.size());

        for (utf8proc_ssize_t pos = 0; pos < size;)
        {
            utf8proc_int32_t cp{-1};
            const auto       step = utf8proc_iterate(u8data + pos, size - pos, &cp);
            if (step <= 0 || cp < 0)
            {
                ++pos;
                continue;
            }

            if (cp < 0x80)
            {
                out.push_back(static_cast<char>(cp));
            }
            else if (const std::string_view mapped = cyrillic_to_latin(cp);
                     !mapped.empty() || cp == 0x042A || cp == 0x044A || cp == 0x042C || cp == 0x044C)
            {
                out.append(mapped);
            }
            else
            {
                // Fold accented Latin letters via NFKD + strip combining marks; keep ASCII base chars.
                std::array<utf8proc_int32_t, 24> decomposed{};
                const auto n = utf8proc_decompose_char(
                    cp,
                    decomposed.data(),
                    static_cast<utf8proc_ssize_t>(decomposed.size()),
                    static_cast<utf8proc_option_t>(UTF8PROC_COMPAT | UTF8PROC_DECOMPOSE | UTF8PROC_STRIPMARK),
                    nullptr);
                bool wrote_ascii = false;
                if (n > 0 && static_cast<size_t>(n) <= decomposed.size())
                {
                    for (utf8proc_ssize_t i = 0; i < n; ++i)
                    {
                        if (decomposed[static_cast<size_t>(i)] >= 0x20 && decomposed[static_cast<size_t>(i)] < 0x7F)
                        {
                            out.push_back(static_cast<char>(decomposed[static_cast<size_t>(i)]));
                            wrote_ascii = true;
                        }
                    }
                }
                if (n != 0 && !wrote_ascii)
                {
                    // Preserve non-Latin/non-Cyrillic scripts (e.g. CJK) untouched rather than dropping them;
                    // n == 0 means a combining mark was stripped by UTF8PROC_STRIPMARK and must be dropped.
                    out.append(utf8.data() + pos, static_cast<size_t>(step));
                }
            }

            pos += step;
        }

        return out;
    }

    std::span<const filename_variable> filename_variables()
    {
        return variables;
    }

    std::expected<void, std::string> validate_filename_template(std::string_view filename_template)
    {
        const auto parsed = parse_template_ast(filename_template);
        if (!parsed)
        {
            return std::unexpected{parsed.error()};
        }
        return {};
    }

    std::expected<std::string, std::string> make_export_filename(const book_item&    book,
                                                                 std::string_view    filename_template,
                                                                 const export_format format)
    {
        export_options opts;
        opts.filename_template = filename_template;
        opts.format            = format;
        return make_export_filename(book, opts);
    }

    std::expected<std::string, std::string> make_export_filename(const book_item&      book,
                                                                 const export_options& options)
    {
        return make_export_filename_checked(book, options, classify_export(book, options.format));
    }

    std::string append_filename_suffix(std::string_view relative_path,
                                       std::string_view extension,
                                       const size_t     counter)
    {
        std::string_view dir_part;
        std::string_view leaf = relative_path;
        if (const auto slash = relative_path.find_last_of("/\\"); slash != std::string_view::npos)
        {
            dir_part = relative_path.substr(0, slash + 1);
            leaf     = relative_path.substr(slash + 1);
        }

        std::string dot_ext;
        if (!extension.empty())
        {
            dot_ext.push_back('.');
            dot_ext.append(extension);
        }

        std::string_view stem = leaf;
        if (!dot_ext.empty() && ends_with_ascii_ci(leaf, dot_ext))
        {
            stem.remove_suffix(dot_ext.size());
        }

        const std::string suffix = std::format(" ({})", counter);
        const size_t      res_cp = book_index::codepoint_count(suffix) + book_index::codepoint_count(dot_ext);
        const size_t      res_b  = suffix.size() + dot_ext.size();

        std::string trimmed = finalize_segment(std::string{stem}, res_cp, res_b, true);
        std::string result;
        result.reserve(dir_part.size() + trimmed.size() + suffix.size() + dot_ext.size());
        result.append(dir_part);
        result.append(trimmed);
        result.append(suffix);
        result.append(dot_ext);
        return result;
    }

    std::expected<std::vector<std::byte>, std::string> render_book_bytes(const book_collection& collection,
                                                                         const book_item&       book,
                                                                         const export_format    format,
                                                                         std::string_view       inner_stem,
                                                                         export_archive_cache*  archive_cache,
                                                                         const size_t           max_bytes,
                                                                         const std::atomic<bool>* cancel)
    {
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return std::unexpected{"cancelled"};
        }

        const auto compat = classify_export(book, format);
        if (compat == export_compatibility::unsupported)
        {
            return std::unexpected{unsupported_conversion_error(book, format)};
        }

        if (max_bytes > 0 && book.file.size > max_bytes)
        {
            return std::unexpected{"book exceeds maximum allowed size"};
        }

        const auto archive_path = book_archive_path(collection, book);
        if (!archive_path)
        {
            return std::unexpected{archive_path.error()};
        }

        std::error_code ec;
        if (!std::filesystem::exists(*archive_path, ec))
        {
            return std::unexpected{to_utf8(wxString::Format(_("source archive does not exist: \"%s\""),
                                                            wxString::FromUTF8(path_to_utf8(*archive_path))))};
        }

        const auto member = book_member_name(book);
        if (!member)
        {
            return std::unexpected{member.error()};
        }

        zip_reader  local_reader;
        zip_reader* reader = &local_reader;

        if (archive_cache)
        {
            if (archive_cache->archive_path != *archive_path)
            {
                archive_cache->archive_path.clear();
                if (const auto opened = archive_cache->reader.open(*archive_path); !opened)
                {
                    return std::unexpected{opened.error()};
                }
                archive_cache->archive_path = *archive_path;
            }
            reader = &archive_cache->reader;
        }
        else if (const auto opened = local_reader.open(*archive_path); !opened)
        {
            return std::unexpected{opened.error()};
        }

        auto data = reader->read_member(*member, max_bytes);
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return std::unexpected{"cancelled"};
        }
        if (!data)
        {
            return std::unexpected{std::format("{}: {}", path_to_utf8(*archive_path), data.error())};
        }

        if (max_bytes > 0 && data->size() > max_bytes)
        {
            return std::unexpected{"extracted book exceeds maximum allowed size"};
        }

        std::vector<std::byte> output_bytes;
        if (compat == export_compatibility::passthrough)
        {
            output_bytes = std::move(*data);
        }
        else if (format == export_format::fb2_zip)
        {
            const std::string stem       = basename_stem_for_fb2_zip(inner_stem);
            const std::string inner_name = std::format("{}.fb2", stem);

            convert::zip_writer zw;
            if (const auto started = zw.begin(); !started)
            {
                return std::unexpected{started.error()};
            }
            if (const auto added = zw.add_deflated(inner_name, *data); !added)
            {
                return std::unexpected{added.error()};
            }
            auto zipped = zw.finish();
            if (!zipped)
            {
                return std::unexpected{zipped.error()};
            }
            output_bytes = std::move(*zipped);
        }
        else if (format == export_format::txt || format == export_format::markdown)
        {
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }
            const auto doc = convert::parse_fb2(*data, make_fallback_metadata(book));
            if (!doc)
            {
                return std::unexpected{doc.error()};
            }
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }
            const std::string rendered =
                format == export_format::txt ? convert::render_txt(*doc) : convert::render_markdown(*doc);
            output_bytes.resize(rendered.size());
            if (!rendered.empty())
            {
                std::memcpy(output_bytes.data(), rendered.data(), rendered.size());
            }
        }
        else if (format == export_format::epub2 || format == export_format::epub3
                 || format == export_format::kepub2 || format == export_format::kepub3)
        {
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }
            const auto doc = convert::parse_fb2(*data, make_fallback_metadata(book));
            if (!doc)
            {
                return std::unexpected{doc.error()};
            }
            if (cancel && cancel->load(std::memory_order_relaxed))
            {
                return std::unexpected{"cancelled"};
            }

            convert::epub_variant variant = convert::epub_variant::epub3;
            switch (format)
            {
            case export_format::epub2:  variant = convert::epub_variant::epub2;  break;
            case export_format::epub3:  variant = convert::epub_variant::epub3;  break;
            case export_format::kepub2: variant = convert::epub_variant::kepub2; break;
            case export_format::kepub3: variant = convert::epub_variant::kepub3; break;
            default: break;
            }

            auto epub = convert::build_epub(*doc, variant);
            if (!epub)
            {
                return std::unexpected{epub.error()};
            }
            output_bytes = std::move(*epub);
        }
        else
        {
            return std::unexpected{unsupported_conversion_error(book, format)};
        }

        if (max_bytes > 0 && output_bytes.size() > max_bytes)
        {
            return std::unexpected{"converted book exceeds maximum allowed size"};
        }

        return output_bytes;
    }

    std::expected<std::filesystem::path, std::string> export_book_to_path(const book_collection&       collection,
                                                                          const book_item&             book,
                                                                          const std::filesystem::path& target_path,
                                                                          const export_format          format,
                                                                          export_archive_cache*        archive_cache,
                                                                          const std::atomic<bool>*     cancel)
    {
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return std::unexpected{"cancelled"};
        }

        const auto parent = target_path.parent_path();
        if (!parent.empty())
        {
            std::error_code dir_ec;
            std::filesystem::create_directories(parent, dir_ec);
            if (dir_ec)
            {
                return std::unexpected{to_utf8(wxString::Format(_("can not create directory \"%s\": %s"),
                                                                wxString::FromUTF8(path_to_utf8(parent)),
                                                                error_message_to_wx(dir_ec.message())))};
            }
        }

        const std::string leaf_name = path_to_utf8(target_path.filename());
        auto              rendered  = render_book_bytes(collection, book, format, leaf_name, archive_cache, 0, cancel);
        if (!rendered)
        {
            return std::unexpected{rendered.error()};
        }
        if (cancel && cancel->load(std::memory_order_relaxed))
        {
            return std::unexpected{"cancelled"};
        }

        auto temp = target_path;
        temp += ".part";

        int       error{};
        const int fd = create_exclusive(temp, error);

        if (fd < 0)
        {
            const wxString reason = error == EEXIST
                                        ? _("the temporary file already exists")
                                        : error_message_to_wx(std::error_code{error, std::generic_category()}.message());
            return std::unexpected{to_utf8(wxString::Format(_("can not create file \"%s\": %s"),
                                                            wxString::FromUTF8(path_to_utf8(temp)),
                                                            reason))};
        }

        const bool written = write_all(fd, *rendered);
        const bool closed  = close_file(fd);

        if (!written || !closed)
        {
            std::error_code rm_ec;
            std::filesystem::remove(temp, rm_ec);
            return std::unexpected{to_utf8(wxString::Format(_("can not write file: \"%s\""),
                                                            wxString::FromUTF8(path_to_utf8(temp))))};
        }

        std::error_code target_ec;
        const auto      target_type = std::filesystem::symlink_status(target_path, target_ec).type();
        if (!target_ec && target_type == std::filesystem::file_type::directory)
        {
            std::error_code rm_ec;
            std::filesystem::remove(temp, rm_ec);
            return std::unexpected{to_utf8(wxString::Format(_("can not replace file \"%s\": target is a directory"),
                                                            wxString::FromUTF8(path_to_utf8(target_path))))};
        }

        if (const auto replaced = atomic_replace(temp, target_path); !replaced)
        {
            return std::unexpected{to_utf8(wxString::Format(_("can not replace file \"%s\": %s"),
                                                            wxString::FromUTF8(path_to_utf8(target_path)),
                                                            error_message_to_wx(replaced.error())))};
        }

        return target_path;
    }

    std::expected<std::filesystem::path, std::string> export_book(const book_collection&       collection,
                                                                  const book_item&             book,
                                                                  const std::filesystem::path& output_dir,
                                                                  std::string_view             filename_template,
                                                                  const export_format          format,
                                                                  export_archive_cache*        archive_cache)
    {
        export_options opts;
        opts.filename_template = filename_template;
        opts.format            = format;
        return export_book(collection, book, output_dir, opts, archive_cache);
    }

    std::expected<std::filesystem::path, std::string> export_book(const book_collection&       collection,
                                                                  const book_item&             book,
                                                                  const std::filesystem::path& output_dir,
                                                                  const export_options&        options,
                                                                  export_archive_cache*        archive_cache)
    {
        const auto compat   = classify_export(book, options.format);
        const auto filename = make_export_filename_checked(book, options, compat);
        if (!filename)
        {
            return std::unexpected{filename.error()};
        }

        std::error_code ec;
        if (!std::filesystem::exists(output_dir, ec) || !std::filesystem::is_directory(output_dir, ec))
        {
            return std::unexpected{to_utf8(wxString::Format(_("output directory does not exist: \"%s\""),
                                                            wxString::FromUTF8(path_to_utf8(output_dir))))};
        }

        const auto target = output_dir / path_from_utf8(*filename);
        return export_book_to_path(collection, book, target, options.format, archive_cache);
    }
}
