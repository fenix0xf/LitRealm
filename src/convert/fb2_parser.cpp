#include "convert/fb2_parser.hpp"

#include "lib/miniz/miniz.h"
#include "lib/pugixml/pugixml.hpp"
#include "lib/utf8proc/utf8proc.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <format>
#include <iterator>
#include <optional>
#include <utility>

namespace litrealm::convert
{
    namespace
    {
        constexpr size_t max_fb2_unpacked_bytes = 256ull * 1024 * 1024;
        constexpr size_t max_single_binary      = 32ull * 1024 * 1024;
        constexpr size_t max_total_binaries     = 256ull * 1024 * 1024;
        constexpr int    max_xml_depth          = 64;

        constexpr char to_ascii_lower(const unsigned char c) noexcept
        {
            return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
        }

        constexpr bool is_ascii_space(const char c) noexcept
        {
            return c == ' ' || c == '\t' || c == '\r' || c == '\n';
        }

        std::string ascii_lower(const std::string_view text)
        {
            std::string out;
            out.reserve(text.size());
            for (const unsigned char c : text)
            {
                out.push_back(to_ascii_lower(c));
            }
            return out;
        }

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

        bool ends_with_ascii_ci(const std::string_view text, const std::string_view suffix) noexcept
        {
            return text.size() >= suffix.size() && ascii_equal_ci(text.substr(text.size() - suffix.size()), suffix);
        }

        std::string_view local_name(const std::string_view name) noexcept
        {
            const auto colon = name.rfind(':');
            return colon == std::string_view::npos ? name : name.substr(colon + 1);
        }

        std::string trim_ascii(const std::string_view text)
        {
            size_t begin = 0;
            size_t end   = text.size();
            while (begin < end && is_ascii_space(text[begin]))
            {
                ++begin;
            }
            while (end > begin && is_ascii_space(text[end - 1]))
            {
                --end;
            }
            return std::string{text.substr(begin, end - begin)};
        }

        std::string collapse_ascii_ws(const std::string_view text)
        {
            std::string out;
            out.reserve(text.size());
            bool prev_space = false;
            for (const char c : text)
            {
                if (is_ascii_space(c))
                {
                    if (!prev_space)
                    {
                        out.push_back(' ');
                        prev_space = true;
                    }
                }
                else
                {
                    out.push_back(c);
                    prev_space = false;
                }
            }
            return out;
        }

        void append_utf8(std::string& out, const uint32_t cp)
        {
            if (cp <= 0x7F)
            {
                out.push_back(static_cast<char>(cp));
            }
            else if (cp <= 0x7FF)
            {
                out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            else if (cp <= 0xFFFF)
            {
                out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            else if (cp <= 0x10FFFF)
            {
                out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        }

        // Exact Unicode mapping tables for bytes 0x80..0xFF.
        constexpr std::array<uint16_t, 128> cp1251_table{
            0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
            0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0xFFFD, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
            0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
            0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457,
            0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E, 0x041F,
            0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427, 0x0428, 0x0429, 0x042A, 0x042B, 0x042C, 0x042D, 0x042E, 0x042F,
            0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437, 0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F,
            0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447, 0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D, 0x044E, 0x044F,
        };

        constexpr std::array<uint16_t, 128> cp1252_table{
            0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
            0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178,
            0x00A0, 0x00A1, 0x00A2, 0x00A3, 0x00A4, 0x00A5, 0x00A6, 0x00A7, 0x00A8, 0x00A9, 0x00AA, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x00AF,
            0x00B0, 0x00B1, 0x00B2, 0x00B3, 0x00B4, 0x00B5, 0x00B6, 0x00B7, 0x00B8, 0x00B9, 0x00BA, 0x00BB, 0x00BC, 0x00BD, 0x00BE, 0x00BF,
            0x00C0, 0x00C1, 0x00C2, 0x00C3, 0x00C4, 0x00C5, 0x00C6, 0x00C7, 0x00C8, 0x00C9, 0x00CA, 0x00CB, 0x00CC, 0x00CD, 0x00CE, 0x00CF,
            0x00D0, 0x00D1, 0x00D2, 0x00D3, 0x00D4, 0x00D5, 0x00D6, 0x00D7, 0x00D8, 0x00D9, 0x00DA, 0x00DB, 0x00DC, 0x00DD, 0x00DE, 0x00DF,
            0x00E0, 0x00E1, 0x00E2, 0x00E3, 0x00E4, 0x00E5, 0x00E6, 0x00E7, 0x00E8, 0x00E9, 0x00EA, 0x00EB, 0x00EC, 0x00ED, 0x00EE, 0x00EF,
            0x00F0, 0x00F1, 0x00F2, 0x00F3, 0x00F4, 0x00F5, 0x00F6, 0x00F7, 0x00F8, 0x00F9, 0x00FA, 0x00FB, 0x00FC, 0x00FD, 0x00FE, 0x00FF,
        };

        constexpr std::array<uint16_t, 128> koi8_r_table{
            0x2500, 0x2502, 0x250C, 0x2510, 0x2514, 0x2518, 0x251C, 0x2524, 0x252C, 0x2534, 0x253C, 0x2580, 0x2584, 0x2588, 0x258C, 0x2590,
            0x2591, 0x2592, 0x2593, 0x2320, 0x25A0, 0x2219, 0x221A, 0x2248, 0x2264, 0x2265, 0x00A0, 0x2321, 0x00B0, 0x00B2, 0x00B7, 0x00F7,
            0x2550, 0x2551, 0x2552, 0x0451, 0x2553, 0x2554, 0x2555, 0x2556, 0x2557, 0x2558, 0x2559, 0x255A, 0x255B, 0x255C, 0x255D, 0x255E,
            0x255F, 0x2560, 0x2561, 0x0401, 0x2562, 0x2563, 0x2564, 0x2565, 0x2566, 0x2567, 0x2568, 0x2569, 0x256A, 0x256B, 0x256C, 0x00A9,
            0x044E, 0x0430, 0x0431, 0x0446, 0x0434, 0x0435, 0x0444, 0x0433, 0x0445, 0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E,
            0x043F, 0x044F, 0x0440, 0x0441, 0x0442, 0x0443, 0x0436, 0x0432, 0x044C, 0x044B, 0x0437, 0x0448, 0x044D, 0x0449, 0x0447, 0x044A,
            0x042E, 0x0410, 0x0411, 0x0426, 0x0414, 0x0415, 0x0424, 0x0413, 0x0425, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E,
            0x041F, 0x042F, 0x0420, 0x0421, 0x0422, 0x0423, 0x0416, 0x0412, 0x042C, 0x042B, 0x0417, 0x0428, 0x042D, 0x0429, 0x0427, 0x042A,
        };

        constexpr std::array<uint16_t, 128> koi8_u_table{
            0x2500, 0x2502, 0x250C, 0x2510, 0x2514, 0x2518, 0x251C, 0x2524, 0x252C, 0x2534, 0x253C, 0x2580, 0x2584, 0x2588, 0x258C, 0x2590,
            0x2591, 0x2592, 0x2593, 0x2320, 0x25A0, 0x2219, 0x221A, 0x2248, 0x2264, 0x2265, 0x00A0, 0x2321, 0x00B0, 0x00B2, 0x00B7, 0x00F7,
            0x2550, 0x2551, 0x2552, 0x0451, 0x0454, 0x2554, 0x0456, 0x0457, 0x2557, 0x2558, 0x2559, 0x255A, 0x255B, 0x0491, 0x255D, 0x255E,
            0x255F, 0x2560, 0x2561, 0x0401, 0x0404, 0x2563, 0x0406, 0x0407, 0x2566, 0x2567, 0x2568, 0x2569, 0x256A, 0x0490, 0x256C, 0x00A9,
            0x044E, 0x0430, 0x0431, 0x0446, 0x0434, 0x0435, 0x0444, 0x0433, 0x0445, 0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E,
            0x043F, 0x044F, 0x0440, 0x0441, 0x0442, 0x0443, 0x0436, 0x0432, 0x044C, 0x044B, 0x0437, 0x0448, 0x044D, 0x0449, 0x0447, 0x044A,
            0x042E, 0x0410, 0x0411, 0x0426, 0x0414, 0x0415, 0x0424, 0x0413, 0x0425, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E,
            0x041F, 0x042F, 0x0420, 0x0421, 0x0422, 0x0423, 0x0416, 0x0412, 0x042C, 0x042B, 0x0417, 0x0428, 0x042D, 0x0429, 0x0427, 0x042A,
        };

        constexpr std::array<uint16_t, 128> iso8859_5_table{
            0x0080, 0x0081, 0x0082, 0x0083, 0x0084, 0x0085, 0x0086, 0x0087, 0x0088, 0x0089, 0x008A, 0x008B, 0x008C, 0x008D, 0x008E, 0x008F,
            0x0090, 0x0091, 0x0092, 0x0093, 0x0094, 0x0095, 0x0096, 0x0097, 0x0098, 0x0099, 0x009A, 0x009B, 0x009C, 0x009D, 0x009E, 0x009F,
            0x00A0, 0x0401, 0x0402, 0x0403, 0x0404, 0x0405, 0x0406, 0x0407, 0x0408, 0x0409, 0x040A, 0x040B, 0x040C, 0x00AD, 0x040E, 0x040F,
            0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E, 0x041F,
            0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427, 0x0428, 0x0429, 0x042A, 0x042B, 0x042C, 0x042D, 0x042E, 0x042F,
            0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437, 0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F,
            0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447, 0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D, 0x044E, 0x044F,
            0x2116, 0x0451, 0x0452, 0x0453, 0x0454, 0x0455, 0x0456, 0x0457, 0x0458, 0x0459, 0x045A, 0x045B, 0x045C, 0x00A7, 0x045E, 0x045F,
        };

        std::string decode_single_byte(const std::span<const uint8_t> data, const std::array<uint16_t, 128>& table)
        {
            std::string out;
            out.reserve(data.size() + data.size() / 2);
            for (const uint8_t b : data)
            {
                if (b < 0x80)
                {
                    out.push_back(static_cast<char>(b));
                }
                else
                {
                    append_utf8(out, table[b - 0x80]);
                }
            }
            return out;
        }

        std::string decode_latin1(const std::span<const uint8_t> data)
        {
            std::string out;
            out.reserve(data.size() + data.size() / 4);
            for (const uint8_t b : data)
            {
                append_utf8(out, b);
            }
            return out;
        }

        std::string decode_utf16(const std::span<const uint8_t> data, const bool little_endian)
        {
            std::string out;
            out.reserve(data.size());

            auto read_u16 = [&](const size_t pos) -> uint16_t
            {
                return little_endian
                           ? static_cast<uint16_t>(data[pos] | (static_cast<uint16_t>(data[pos + 1]) << 8))
                           : static_cast<uint16_t>((static_cast<uint16_t>(data[pos]) << 8) | data[pos + 1]);
            };

            for (size_t i = 0; i + 1 < data.size(); i += 2)
            {
                const uint16_t w1 = read_u16(i);
                if (w1 >= 0xD800 && w1 <= 0xDBFF && i + 3 < data.size())
                {
                    const uint16_t w2 = read_u16(i + 2);
                    if (w2 >= 0xDC00 && w2 <= 0xDFFF)
                    {
                        const uint32_t cp = 0x10000u + ((static_cast<uint32_t>(w1 - 0xD800u) << 10) | (w2 - 0xDC00u));
                        append_utf8(out, cp);
                        i += 2;
                        continue;
                    }
                }
                if (w1 >= 0xD800 && w1 <= 0xDFFF)
                {
                    append_utf8(out, 0xFFFD);
                }
                else
                {
                    append_utf8(out, w1);
                }
            }
            return out;
        }

        bool is_valid_utf8(const std::span<const uint8_t> data) noexcept
        {
            const auto* ptr  = data.data();
            const auto  size = static_cast<utf8proc_ssize_t>(data.size());
            utf8proc_ssize_t pos = 0;

            while (pos < size)
            {
                if (ptr[pos] < 0x80)
                {
                    ++pos;
                    continue;
                }
                utf8proc_int32_t cp{-1};
                const auto       step = utf8proc_iterate(ptr + pos, size - pos, &cp);
                if (step <= 0 || cp < 0)
                {
                    return false;
                }
                pos += step;
            }
            return true;
        }

        std::string extract_prolog_encoding(const std::span<const uint8_t> data)
        {
            const size_t limit = std::min<size_t>(data.size(), 512);
            std::string  prefix;
            prefix.reserve(limit);
            for (size_t i = 0; i < limit; ++i)
            {
                prefix.push_back(data[i] < 0x80 ? static_cast<char>(data[i]) : ' ');
            }

            const auto pi_start = prefix.find("<?xml");
            if (pi_start == std::string::npos)
            {
                return {};
            }
            const auto pi_end = prefix.find("?>", pi_start + 5);
            if (pi_end == std::string::npos)
            {
                return {};
            }

            const std::string_view prolog = std::string_view{prefix}.substr(pi_start, pi_end - pi_start);
            const std::string      lower  = ascii_lower(prolog);
            const auto             enc    = lower.find("encoding");
            if (enc == std::string::npos)
            {
                return {};
            }

            const auto eq = prolog.find('=', enc + 8);
            if (eq == std::string_view::npos)
            {
                return {};
            }

            size_t pos = eq + 1;
            while (pos < prolog.size() && is_ascii_space(prolog[pos]))
            {
                ++pos;
            }
            if (pos >= prolog.size() || (prolog[pos] != '"' && prolog[pos] != '\''))
            {
                return {};
            }

            const char quote = prolog[pos++];
            const auto close = prolog.find(quote, pos);
            if (close == std::string_view::npos)
            {
                return {};
            }

            return ascii_lower(trim_ascii(prolog.substr(pos, close - pos)));
        }

        std::string normalize_to_utf8(const std::span<const std::byte> raw)
        {
            const std::span<const uint8_t> bytes{reinterpret_cast<const uint8_t*>(raw.data()), raw.size()};

            // 1. BOM checks.
            if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
            {
                const auto body = bytes.subspan(3);
                if (is_valid_utf8(body))
                {
                    return std::string{reinterpret_cast<const char*>(body.data()), body.size()};
                }
                return decode_single_byte(body, cp1251_table);
            }
            if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE)
            {
                return decode_utf16(bytes.subspan(2), true);
            }
            if (bytes.size() >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF)
            {
                return decode_utf16(bytes.subspan(2), false);
            }

            // 2. BOM-less UTF-16 heuristic ("<?" or "<F").
            if (bytes.size() >= 4 && bytes[0] == '<' && bytes[1] == 0x00 && bytes[3] == 0x00)
            {
                return decode_utf16(bytes, true);
            }
            if (bytes.size() >= 4 && bytes[0] == 0x00 && bytes[1] == '<' && bytes[2] == 0x00)
            {
                return decode_utf16(bytes, false);
            }

            // 3. XML prolog encoding="..."
            const std::string enc = extract_prolog_encoding(bytes);

            if (enc == "windows-1251" || enc == "cp1251" || enc == "win-1251" || enc == "win1251")
            {
                return decode_single_byte(bytes, cp1251_table);
            }
            if (enc == "windows-1252" || enc == "cp1252" || enc == "win-1252" || enc == "win1252")
            {
                return decode_single_byte(bytes, cp1252_table);
            }
            if (enc == "koi8-r" || enc == "koi8r")
            {
                return decode_single_byte(bytes, koi8_r_table);
            }
            if (enc == "koi8-u" || enc == "koi8u")
            {
                return decode_single_byte(bytes, koi8_u_table);
            }
            if (enc == "iso-8859-5" || enc == "iso8859-5" || enc == "cyrillic")
            {
                return decode_single_byte(bytes, iso8859_5_table);
            }
            if (enc == "iso-8859-1" || enc == "iso8859-1" || enc == "latin1" || enc == "latin-1")
            {
                return decode_latin1(bytes);
            }

            // Genuine UTF-16 was already detected by BOM or BOM-less NUL-byte heuristic above; an
            // 8-bit XML prolog declaring encoding="utf-16" is stale and must fall through to UTF-8/CP1251.
            // 4. UTF-8 (explicit or omitted), falling back to CP1251 when invalid UTF-8 is encountered.
            if (is_valid_utf8(bytes))
            {
                return std::string{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
            }
            return decode_single_byte(bytes, cp1251_table);
        }

        std::string_view lookup_html_entity(const std::string_view name) noexcept
        {
            struct entity_pair
            {
                std::string_view name;
                std::string_view utf8;
            };
            static constexpr std::array<entity_pair, 32> entities{{
                {"nbsp", "\xC2\xA0"},
                {"mdash", "\xE2\x80\x94"},
                {"ndash", "\xE2\x80\x93"},
                {"laquo", "\xC2\xAB"},
                {"raquo", "\xC2\xBB"},
                {"hellip", "\xE2\x80\xA6"},
                {"copy", "\xC2\xA9"},
                {"reg", "\xC2\xAE"},
                {"trade", "\xE2\x84\xA2"},
                {"times", "\xC3\x97"},
                {"divide", "\xC3\xB7"},
                {"deg", "\xC2\xB0"},
                {"plusmn", "\xC2\xB1"},
                {"sect", "\xC2\xA7"},
                {"para", "\xC2\xB6"},
                {"bull", "\xE2\x80\xA2"},
                {"middot", "\xC2\xB7"},
                {"lsquo", "\xE2\x80\x98"},
                {"rsquo", "\xE2\x80\x99"},
                {"sbquo", "\xE2\x80\x9A"},
                {"ldquo", "\xE2\x80\x9C"},
                {"rdquo", "\xE2\x80\x9D"},
                {"bdquo", "\xE2\x80\x9E"},
                {"lsaquo", "\xE2\x80\xB9"},
                {"rsaquo", "\xE2\x80\xBA"},
                {"shy", "\xC2\xAD"},
                {"thinsp", "\xE2\x80\x89"},
                {"ensp", "\xE2\x80\x82"},
                {"emsp", "\xE2\x80\x83"},
                {"euro", "\xE2\x82\xAC"},
                {"numero", "\xE2\x84\x96"},
                {"minus", "\xE2\x88\x92"},
            }};

            for (const auto& entry : entities)
            {
                if (entry.name == name)
                {
                    return entry.utf8;
                }
            }
            return {};
        }

        // Runs after UTF-8 normalization: strips illegal XML 1.0 control bytes, removes invalid numeric
        // character references (&#0;..&#31; except 9/10/13), and decodes common HTML named entities
        // outside CDATA sections and XML comments.
        std::string sanitize_xml_utf8(const std::string_view input)
        {
            std::string out;
            out.reserve(input.size());

            size_t pos = 0;
            while (pos < input.size())
            {
                // Preserve CDATA sections verbatim (except stripping illegal XML 1.0 control chars).
                if (input.substr(pos, 9) == "<![CDATA[")
                {
                    const auto end = input.find("]]>", pos + 9);
                    const auto stop = end == std::string_view::npos ? input.size() : end + 3;
                    for (size_t i = pos; i < stop; ++i)
                    {
                        const unsigned char c = static_cast<unsigned char>(input[i]);
                        if (c >= 0x20 || c == '\t' || c == '\r' || c == '\n')
                        {
                            out.push_back(static_cast<char>(c));
                        }
                    }
                    pos = stop;
                    continue;
                }

                // Preserve XML comments verbatim (except illegal control bytes).
                if (input.substr(pos, 4) == "<!--")
                {
                    const auto end  = input.find("-->", pos + 4);
                    const auto stop = end == std::string_view::npos ? input.size() : end + 3;
                    for (size_t i = pos; i < stop; ++i)
                    {
                        const unsigned char c = static_cast<unsigned char>(input[i]);
                        if (c >= 0x20 || c == '\t' || c == '\r' || c == '\n')
                        {
                            out.push_back(static_cast<char>(c));
                        }
                    }
                    pos = stop;
                    continue;
                }

                const unsigned char c = static_cast<unsigned char>(input[pos]);
                if (c < 0x20 && c != '\t' && c != '\r' && c != '\n')
                {
                    ++pos;
                    continue;
                }

                if (c == '&')
                {
                    const auto semi = input.find(';', pos + 1);
                    if (semi != std::string_view::npos)
                    {
                        const std::string_view entity = input.substr(pos + 1, semi - pos - 1);

                        if (entity.size() >= 2 && entity.front() == '#')
                        {
                            const bool is_hex = (entity[1] == 'x' || entity[1] == 'X');
                            const auto digits = is_hex ? entity.substr(2) : entity.substr(1);
                            const bool all_digits =
                                !digits.empty()
                                && std::ranges::all_of(digits, [is_hex](const unsigned char ch)
                                {
                                    if (ch >= '0' && ch <= '9') return true;
                                    return is_hex && ((ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F'));
                                });

                            if (all_digits)
                            {
                                uint32_t   code = 0;
                                const auto res  = std::from_chars(digits.data(), digits.data() + digits.size(), code, is_hex ? 16 : 10);
                                const bool parsed_in_range = (res.ec == std::errc{} && res.ptr == digits.data() + digits.size());
                                const bool legal_xml10 =
                                    parsed_in_range
                                    && (code == 0x9 || code == 0xA || code == 0xD
                                        || (code >= 0x20 && code <= 0xD7FF)
                                        || (code >= 0xE000 && code <= 0xFFFD)
                                        || (code >= 0x10000 && code <= 0x10FFFF));
                                if (!legal_xml10)
                                {
                                    // Strip both illegal XML 1.0 codepoints and overflowing numeric entities
                                    // (which pugixml would wrap mod 2^32, potentially injecting a NUL byte).
                                    pos = semi + 1;
                                    continue;
                                }
                            }
                        }
                        else if (semi - pos <= 16
                                 && entity != "amp" && entity != "lt" && entity != "gt" && entity != "quot" && entity != "apos")
                        {
                            if (const auto replacement = lookup_html_entity(entity); !replacement.empty())
                            {
                                out.append(replacement);
                                pos = semi + 1;
                                continue;
                            }
                        }
                    }
                }

                out.push_back(static_cast<char>(c));
                ++pos;
            }

            return out;
        }

        std::expected<std::optional<std::vector<std::byte>>, std::string> maybe_unpack_fb2_zip(
            const std::span<const std::byte> raw)
        {
            if (raw.size() < 4 || std::to_integer<uint8_t>(raw[0]) != 'P' || std::to_integer<uint8_t>(raw[1]) != 'K'
                || std::to_integer<uint8_t>(raw[2]) != 0x03 || std::to_integer<uint8_t>(raw[3]) != 0x04)
            {
                return std::nullopt;
            }

            mz_zip_archive zip{};
            if (!mz_zip_reader_init_mem(&zip, raw.data(), raw.size(), 0))
            {
                return std::unexpected{"invalid fb2.zip archive"};
            }

            struct zip_guard
            {
                mz_zip_archive* z;
                ~zip_guard() { mz_zip_reader_end(z); }
            } guard{&zip};

            const mz_uint count        = mz_zip_reader_get_num_files(&zip);
            int           chosen_index = -1;
            int           single_file  = -1;
            int           file_count   = 0;

            auto is_macos_metadata_entry = [](const std::string_view name) noexcept -> bool
            {
                if (name.starts_with("__MACOSX/") || name.find("/__MACOSX/") != std::string_view::npos)
                {
                    return true;
                }
                const auto slash = name.find_last_of("/\\");
                const auto base  = slash == std::string_view::npos ? name : name.substr(slash + 1);
                return base.starts_with("._");
            };

            for (mz_uint i = 0; i < count; ++i)
            {
                if (mz_zip_reader_is_file_a_directory(&zip, i))
                {
                    continue;
                }

                mz_zip_archive_file_stat st{};
                if (!mz_zip_reader_file_stat(&zip, i, &st) || is_macos_metadata_entry(st.m_filename))
                {
                    continue;
                }

                ++file_count;
                single_file = static_cast<int>(i);

                if (ends_with_ascii_ci(st.m_filename, ".fb2"))
                {
                    chosen_index = static_cast<int>(i);
                    break;
                }
            }

            if (chosen_index < 0 && file_count == 1)
            {
                chosen_index = single_file;
            }

            if (chosen_index < 0)
            {
                return std::unexpected{"no .fb2 file found inside fb2.zip"};
            }

            mz_zip_archive_file_stat st{};
            if (!mz_zip_reader_file_stat(&zip, static_cast<mz_uint>(chosen_index), &st))
            {
                return std::unexpected{"failed to stat .fb2 member inside fb2.zip"};
            }

            if (st.m_uncomp_size > max_fb2_unpacked_bytes)
            {
                return std::unexpected{"uncompressed .fb2 inside fb2.zip exceeds size limit"};
            }

            std::vector<std::byte> out(static_cast<size_t>(st.m_uncomp_size));
            if (!out.empty()
                && !mz_zip_reader_extract_to_mem(&zip, static_cast<mz_uint>(chosen_index), out.data(), out.size(), 0))
            {
                return std::unexpected{"failed to extract .fb2 member from fb2.zip"};
            }

            return out;
        }

        // Pure C++23 whitespace-tolerant Base64 decoder.
        std::vector<std::byte> decode_base64(const std::string_view input, const size_t max_bytes)
        {
            static constexpr auto table = []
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

            std::vector<std::byte> out;
            out.reserve(std::min(max_bytes, (input.size() / 4) * 3));

            uint32_t acc  = 0;
            int      bits = 0;

            for (const unsigned char c : input)
            {
                if (c == '=')
                {
                    break;
                }
                const int8_t v = table[c];
                if (v < 0)
                {
                    continue;
                }
                acc = (acc << 6) | static_cast<uint32_t>(v);
                bits += 6;
                if (bits >= 8)
                {
                    bits -= 8;
                    if (out.size() >= max_bytes)
                    {
                        return {};
                    }
                    out.push_back(static_cast<std::byte>((acc >> bits) & 0xFFu));
                }
            }

            return out;
        }

        std::pair<std::string, std::string> detect_media_type(const std::span<const std::byte> data,
                                                              const std::string_view           declared_type)
        {
            const std::span<const uint8_t> b{reinterpret_cast<const uint8_t*>(data.data()), data.size()};

            if (b.size() >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF)
            {
                return {"image/jpeg", "jpg"};
            }
            if (b.size() >= 8 && b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G' && b[4] == 0x0D && b[5] == 0x0A
                && b[6] == 0x1A && b[7] == 0x0A)
            {
                return {"image/png", "png"};
            }
            if (b.size() >= 6 && std::memcmp(b.data(), "GIF87a", 6) == 0)
            {
                return {"image/gif", "gif"};
            }
            if (b.size() >= 6 && std::memcmp(b.data(), "GIF89a", 6) == 0)
            {
                return {"image/gif", "gif"};
            }
            if (b.size() >= 12 && std::memcmp(b.data(), "RIFF", 4) == 0 && std::memcmp(b.data() + 8, "WEBP", 4) == 0)
            {
                return {"image/webp", "webp"};
            }

            const size_t           prefix_len = std::min<size_t>(b.size(), 256);
            const std::string_view prefix{reinterpret_cast<const char*>(b.data()), prefix_len};
            if (prefix.find("<svg") != std::string_view::npos || prefix.find("<SVG") != std::string_view::npos)
            {
                return {"image/svg+xml", "svg"};
            }

            const std::string decl = ascii_lower(trim_ascii(declared_type));
            if (decl == "image/jpeg" || decl == "image/jpg") return {"image/jpeg", "jpg"};
            if (decl == "image/png") return {"image/png", "png"};
            if (decl == "image/gif") return {"image/gif", "gif"};
            if (decl == "image/webp") return {"image/webp", "webp"};
            if (decl == "image/svg+xml") return {"image/svg+xml", "svg"};

            return {decl.empty() ? "application/octet-stream" : decl, "bin"};
        }

        // XML attribute lookup by local name (handles l:href, xlink:href, href, etc.).
        std::string get_attr_local(const pugi::xml_node node, const std::string_view target)
        {
            for (const auto attr : node.attributes())
            {
                if (ascii_equal_ci(local_name(attr.name()), target))
                {
                    return attr.value();
                }
            }
            return {};
        }

        pugi::xml_node find_child_local(const pugi::xml_node parent, const std::string_view target)
        {
            for (const auto child : parent.children())
            {
                if (child.type() == pugi::node_element && ascii_equal_ci(local_name(child.name()), target))
                {
                    return child;
                }
            }
            return {};
        }

        std::string collect_text_all(const pugi::xml_node node, const int depth = 0)
        {
            std::string out;
            if (depth > max_xml_depth)
            {
                return out;
            }
            for (const auto child : node.children())
            {
                if (child.type() == pugi::node_pcdata || child.type() == pugi::node_cdata)
                {
                    out.append(child.value());
                }
                else if (child.type() == pugi::node_element)
                {
                    out.append(collect_text_all(child, depth + 1));
                }
            }
            return out;
        }

        std::string collect_direct_pcdata_cdata(const pugi::xml_node node)
        {
            std::string out;
            for (const auto child : node.children())
            {
                if (child.type() == pugi::node_pcdata || child.type() == pugi::node_cdata)
                {
                    out.append(child.value());
                }
            }
            return out;
        }

        void trim_outer_inline_ws(std::vector<fb2_inline>& runs)
        {
            // Trim leading ASCII whitespace from leftmost text leaf.
            auto trim_left = [](auto&& self, std::vector<fb2_inline>& list) -> void
            {
                while (!list.empty())
                {
                    auto& front = list.front();
                    if (front.kind == inline_kind::text)
                    {
                        size_t pos = 0;
                        while (pos < front.text.size() && is_ascii_space(front.text[pos]))
                        {
                            ++pos;
                        }
                        front.text.erase(0, pos);
                        if (front.text.empty())
                        {
                            list.erase(list.begin());
                            continue;
                        }
                        return;
                    }
                    if (!front.children.empty() && front.kind != inline_kind::code)
                    {
                        self(self, front.children);
                    }
                    return;
                }
            };

            auto trim_right = [](auto&& self, std::vector<fb2_inline>& list) -> void
            {
                while (!list.empty())
                {
                    auto& back = list.back();
                    if (back.kind == inline_kind::text)
                    {
                        while (!back.text.empty() && is_ascii_space(back.text.back()))
                        {
                            back.text.pop_back();
                        }
                        if (back.text.empty())
                        {
                            list.pop_back();
                            continue;
                        }
                        return;
                    }
                    if (!back.children.empty() && back.kind != inline_kind::code)
                    {
                        self(self, back.children);
                    }
                    return;
                }
            };

            trim_left(trim_left, runs);
            trim_right(trim_right, runs);
        }

        std::vector<fb2_inline> parse_inlines(const pugi::xml_node node, const bool preserve_ws = false, const int depth = 0)
        {
            std::vector<fb2_inline> runs;
            if (depth > max_xml_depth)
            {
                return runs;
            }

            for (const auto child : node.children())
            {
                if (child.type() == pugi::node_pcdata || child.type() == pugi::node_cdata)
                {
                    std::string value = preserve_ws ? std::string{child.value()} : collapse_ascii_ws(child.value());
                    if (!value.empty())
                    {
                        runs.push_back(fb2_inline{.kind = inline_kind::text, .text = std::move(value)});
                    }
                    continue;
                }

                if (child.type() != pugi::node_element)
                {
                    continue;
                }

                const auto tag = local_name(child.name());
                fb2_inline item;
                item.id = get_attr_local(child, "id");

                if (ascii_equal_ci(tag, "strong") || ascii_equal_ci(tag, "b"))
                {
                    item.kind     = inline_kind::strong;
                    item.children = parse_inlines(child, preserve_ws, depth + 1);
                }
                else if (ascii_equal_ci(tag, "emphasis") || ascii_equal_ci(tag, "em") || ascii_equal_ci(tag, "i"))
                {
                    item.kind     = inline_kind::emphasis;
                    item.children = parse_inlines(child, preserve_ws, depth + 1);
                }
                else if (ascii_equal_ci(tag, "strikethrough") || ascii_equal_ci(tag, "s"))
                {
                    item.kind     = inline_kind::strikethrough;
                    item.children = parse_inlines(child, preserve_ws, depth + 1);
                }
                else if (ascii_equal_ci(tag, "sub"))
                {
                    item.kind     = inline_kind::sub;
                    item.children = parse_inlines(child, preserve_ws, depth + 1);
                }
                else if (ascii_equal_ci(tag, "sup"))
                {
                    item.kind     = inline_kind::sup;
                    item.children = parse_inlines(child, preserve_ws, depth + 1);
                }
                else if (ascii_equal_ci(tag, "code"))
                {
                    item.kind     = inline_kind::code;
                    item.children = parse_inlines(child, true, depth + 1);
                }
                else if (ascii_equal_ci(tag, "style"))
                {
                    item.kind     = inline_kind::style;
                    item.children = parse_inlines(child, preserve_ws, depth + 1);
                }
                else if (ascii_equal_ci(tag, "a"))
                {
                    item.kind     = inline_kind::link;
                    item.href     = get_attr_local(child, "href");
                    item.children = parse_inlines(child, preserve_ws, depth + 1);
                }
                else if (ascii_equal_ci(tag, "image"))
                {
                    item.kind = inline_kind::image;
                    item.href = get_attr_local(child, "href");
                    item.alt  = get_attr_local(child, "alt");
                }
                else
                {
                    // Unknown inline tag: flatten children so text is never silently dropped.
                    auto nested = parse_inlines(child, preserve_ws, depth + 1);
                    runs.insert(runs.end(), std::make_move_iterator(nested.begin()), std::make_move_iterator(nested.end()));
                    continue;
                }

                runs.push_back(std::move(item));
            }

            return runs;
        }

        std::vector<fb2_inline> parse_trimmed_inlines(const pugi::xml_node node)
        {
            auto runs = parse_inlines(node);
            trim_outer_inline_ws(runs);
            return runs;
        }

        std::vector<fb2_block> parse_block_list(pugi::xml_node parent, int depth = 0);

        fb2_block parse_poem(const pugi::xml_node node, const int depth)
        {
            fb2_block block;
            block.kind = block_kind::poem;
            block.id   = get_attr_local(node, "id");

            for (const auto child : node.children())
            {
                if (child.type() != pugi::node_element)
                {
                    continue;
                }
                const auto tag = local_name(child.name());
                if (ascii_equal_ci(tag, "title"))
                {
                    auto title_blocks = parse_block_list(child, depth + 1);
                    block.poem_title.insert(block.poem_title.end(),
                                            std::make_move_iterator(title_blocks.begin()),
                                            std::make_move_iterator(title_blocks.end()));
                }
                else if (ascii_equal_ci(tag, "subtitle"))
                {
                    fb2_block sub;
                    sub.kind    = block_kind::subtitle;
                    sub.id      = get_attr_local(child, "id");
                    sub.inlines = parse_trimmed_inlines(child);
                    block.poem_title.push_back(std::move(sub));
                }
                else if (ascii_equal_ci(tag, "epigraph"))
                {
                    fb2_block ep;
                    ep.kind     = block_kind::epigraph;
                    ep.id       = get_attr_local(child, "id");
                    ep.children = parse_block_list(child, depth + 1);
                    block.poem_epigraphs.push_back(std::move(ep));
                }
                else if (ascii_equal_ci(tag, "stanza"))
                {
                    fb2_stanza stanza;
                    for (const auto sc : child.children())
                    {
                        if (sc.type() != pugi::node_element)
                        {
                            continue;
                        }
                        const auto stag = local_name(sc.name());
                        if (ascii_equal_ci(stag, "title"))
                        {
                            auto tb = parse_block_list(sc, depth + 1);
                            stanza.title.insert(stanza.title.end(),
                                                std::make_move_iterator(tb.begin()),
                                                std::make_move_iterator(tb.end()));
                        }
                        else if (ascii_equal_ci(stag, "subtitle"))
                        {
                            fb2_block sub;
                            sub.kind    = block_kind::subtitle;
                            sub.id      = get_attr_local(sc, "id");
                            sub.inlines = parse_trimmed_inlines(sc);
                            stanza.subtitles.push_back(std::move(sub));
                        }
                        else if (ascii_equal_ci(stag, "v"))
                        {
                            stanza.lines.push_back(parse_trimmed_inlines(sc));
                        }
                    }
                    block.stanzas.push_back(std::move(stanza));
                }
                else if (ascii_equal_ci(tag, "text-author"))
                {
                    fb2_block ta;
                    ta.kind    = block_kind::text_author;
                    ta.id      = get_attr_local(child, "id");
                    ta.inlines = parse_trimmed_inlines(child);
                    block.poem_tail.push_back(std::move(ta));
                }
                else if (ascii_equal_ci(tag, "date"))
                {
                    fb2_block dt;
                    dt.kind    = block_kind::date;
                    dt.id      = get_attr_local(child, "id");
                    dt.inlines = parse_trimmed_inlines(child);
                    block.poem_tail.push_back(std::move(dt));
                }
            }

            return block;
        }

        fb2_block parse_table(const pugi::xml_node node)
        {
            fb2_block block;
            block.kind = block_kind::table;
            block.id   = get_attr_local(node, "id");

            for (const auto row_node : node.children())
            {
                if (row_node.type() != pugi::node_element || !ascii_equal_ci(local_name(row_node.name()), "tr"))
                {
                    continue;
                }
                fb2_table_row row;
                for (const auto cell_node : row_node.children())
                {
                    if (cell_node.type() != pugi::node_element)
                    {
                        continue;
                    }
                    const auto ctag = local_name(cell_node.name());
                    if (!ascii_equal_ci(ctag, "th") && !ascii_equal_ci(ctag, "td"))
                    {
                        continue;
                    }
                    fb2_table_cell cell;
                    cell.is_header = ascii_equal_ci(ctag, "th");
                    cell.id        = get_attr_local(cell_node, "id");

                    if (const auto cs = get_attr_local(cell_node, "colspan"); !cs.empty())
                    {
                        int v = 1;
                        if (std::from_chars(cs.data(), cs.data() + cs.size(), v).ec == std::errc{} && v > 0)
                        {
                            cell.colspan = v;
                        }
                    }
                    if (const auto rs = get_attr_local(cell_node, "rowspan"); !rs.empty())
                    {
                        int v = 1;
                        if (std::from_chars(rs.data(), rs.data() + rs.size(), v).ec == std::errc{} && v > 0)
                        {
                            cell.rowspan = v;
                        }
                    }

                    cell.inlines = parse_trimmed_inlines(cell_node);
                    row.cells.push_back(std::move(cell));
                }
                if (!row.cells.empty())
                {
                    block.rows.push_back(std::move(row));
                }
            }

            return block;
        }

        void parse_single_block(const pugi::xml_node child, std::vector<fb2_block>& out, const int depth = 0)
        {
            if (depth > max_xml_depth)
            {
                return;
            }
            const auto tag = local_name(child.name());

            if (ascii_equal_ci(tag, "p"))
            {
                fb2_block b;
                b.kind    = block_kind::paragraph;
                b.id      = get_attr_local(child, "id");
                b.inlines = parse_trimmed_inlines(child);
                out.push_back(std::move(b));
            }
            else if (ascii_equal_ci(tag, "empty-line"))
            {
                out.push_back(fb2_block{.kind = block_kind::empty_line});
            }
            else if (ascii_equal_ci(tag, "subtitle"))
            {
                fb2_block b;
                b.kind    = block_kind::subtitle;
                b.id      = get_attr_local(child, "id");
                b.inlines = parse_trimmed_inlines(child);
                out.push_back(std::move(b));
            }
            else if (ascii_equal_ci(tag, "text-author"))
            {
                fb2_block b;
                b.kind    = block_kind::text_author;
                b.id      = get_attr_local(child, "id");
                b.inlines = parse_trimmed_inlines(child);
                out.push_back(std::move(b));
            }
            else if (ascii_equal_ci(tag, "date"))
            {
                fb2_block b;
                b.kind    = block_kind::date;
                b.id      = get_attr_local(child, "id");
                b.inlines = parse_trimmed_inlines(child);
                out.push_back(std::move(b));
            }
            else if (ascii_equal_ci(tag, "image"))
            {
                fb2_block b;
                b.kind = block_kind::image;
                b.id   = get_attr_local(child, "id");
                b.href = get_attr_local(child, "href");
                b.alt  = get_attr_local(child, "alt");
                out.push_back(std::move(b));
            }
            else if (ascii_equal_ci(tag, "epigraph"))
            {
                fb2_block b;
                b.kind     = block_kind::epigraph;
                b.id       = get_attr_local(child, "id");
                b.children = parse_block_list(child, depth + 1);
                out.push_back(std::move(b));
            }
            else if (ascii_equal_ci(tag, "cite"))
            {
                fb2_block b;
                b.kind     = block_kind::cite;
                b.id       = get_attr_local(child, "id");
                b.children = parse_block_list(child, depth + 1);
                out.push_back(std::move(b));
            }
            else if (ascii_equal_ci(tag, "poem"))
            {
                out.push_back(parse_poem(child, depth + 1));
            }
            else if (ascii_equal_ci(tag, "table"))
            {
                out.push_back(parse_table(child));
            }
            else if (ascii_equal_ci(tag, "annotation"))
            {
                auto nested = parse_block_list(child, depth + 1);
                out.insert(out.end(), std::make_move_iterator(nested.begin()), std::make_move_iterator(nested.end()));
            }
        }

        std::vector<fb2_block> parse_block_list(const pugi::xml_node parent, const int depth)
        {
            std::vector<fb2_block> out;
            if (depth > max_xml_depth)
            {
                return out;
            }
            for (const auto child : parent.children())
            {
                if (child.type() == pugi::node_element)
                {
                    parse_single_block(child, out, depth);
                }
            }
            return out;
        }

        void parse_title_node(const pugi::xml_node   title_node,
                              std::vector<std::string>& lines,
                              std::vector<fb2_block>&   blocks)
        {
            for (const auto child : title_node.children())
            {
                if (child.type() != pugi::node_element)
                {
                    continue;
                }
                const auto tag = local_name(child.name());
                if (ascii_equal_ci(tag, "p"))
                {
                    fb2_block b;
                    b.kind    = block_kind::paragraph;
                    b.id      = get_attr_local(child, "id");
                    b.inlines = parse_trimmed_inlines(child);
                    const auto text = trim_ascii(plain_text_of(b.inlines));
                    if (!text.empty())
                    {
                        lines.push_back(text);
                    }
                    blocks.push_back(std::move(b));
                }
                else if (ascii_equal_ci(tag, "empty-line"))
                {
                    blocks.push_back(fb2_block{.kind = block_kind::empty_line});
                }
            }
        }

        fb2_section parse_section(const pugi::xml_node node, const int depth = 0)
        {
            fb2_section sec;
            if (depth > max_xml_depth)
            {
                return sec;
            }
            sec.id = get_attr_local(node, "id");

            for (const auto child : node.children())
            {
                if (child.type() != pugi::node_element)
                {
                    continue;
                }
                const auto tag = local_name(child.name());
                if (ascii_equal_ci(tag, "title"))
                {
                    parse_title_node(child, sec.title_lines, sec.title_blocks);
                }
                else if (ascii_equal_ci(tag, "section"))
                {
                    sec.subsections.push_back(parse_section(child, depth + 1));
                }
                else
                {
                    parse_single_block(child, sec.blocks, depth);
                }
            }

            return sec;
        }

        void append_unid_subsection_blocks(const fb2_section& sec, std::vector<fb2_block>& dst)
        {
            for (const auto& tb : sec.title_blocks)
            {
                dst.push_back(tb);
            }
            for (const auto& b : sec.blocks)
            {
                dst.push_back(b);
            }
            for (const auto& sub : sec.subsections)
            {
                if (sub.id.empty())
                {
                    append_unid_subsection_blocks(sub, dst);
                }
            }
        }

        void add_note_unique(fb2_document& doc, fb2_note note)
        {
            if (note.id.empty() || doc.note_index.contains(note.id))
            {
                return;
            }
            const size_t idx = doc.notes.size();
            doc.note_index.emplace(note.id, idx);
            doc.notes.push_back(std::move(note));
        }

        void collect_notes_from_section(const fb2_section& section, fb2_document& doc)
        {
            if (!section.id.empty())
            {
                fb2_note note;
                note.id = section.id;
                for (size_t i = 0; i < section.title_lines.size(); ++i)
                {
                    if (i > 0) note.title.append(" ");
                    note.title.append(section.title_lines[i]);
                }
                note.blocks = section.blocks;
                for (const auto& sub : section.subsections)
                {
                    if (sub.id.empty())
                    {
                        append_unid_subsection_blocks(sub, note.blocks);
                    }
                }
                add_note_unique(doc, std::move(note));
            }
            else
            {
                // Wild FB2 fallback: notes placed on individual <p id="..."> blocks inside an un-ID'd section.
                for (const auto& b : section.blocks)
                {
                    if (!b.id.empty())
                    {
                        fb2_note note;
                        note.id = b.id;
                        note.blocks.push_back(b);
                        add_note_unique(doc, std::move(note));
                    }
                }
            }

            for (const auto& sub : section.subsections)
            {
                collect_notes_from_section(sub, doc);
            }
        }

        std::string parse_author_name(const pugi::xml_node author_node)
        {
            auto child_text = [&](const std::string_view name) -> std::string
            {
                if (const auto n = find_child_local(author_node, name))
                {
                    return trim_ascii(collapse_ascii_ws(collect_text_all(n)));
                }
                return {};
            };

            const std::string first  = child_text("first-name");
            const std::string middle = child_text("middle-name");
            const std::string last   = child_text("last-name");
            const std::string nick   = child_text("nickname");

            std::string full;
            auto        append_part = [&](const std::string& p)
            {
                if (p.empty()) return;
                if (!full.empty()) full.push_back(' ');
                full.append(p);
            };
            append_part(first);
            append_part(middle);
            append_part(last);

            if (full.empty())
            {
                full = nick;
            }
            return full;
        }
    }

    const fb2_binary* fb2_document::find_binary(std::string_view href_or_id) const
    {
        if (!href_or_id.empty() && href_or_id.front() == '#')
        {
            href_or_id.remove_prefix(1);
        }
        if (const auto it = binary_index.find(std::string{href_or_id}); it != binary_index.end())
        {
            return &binaries[it->second];
        }
        if (const auto it = binary_index_ci.find(ascii_lower(href_or_id)); it != binary_index_ci.end())
        {
            return &binaries[it->second];
        }
        return nullptr;
    }

    std::string plain_text_of(const std::span<const fb2_inline> inlines)
    {
        std::string out;
        for (const auto& run : inlines)
        {
            if (run.kind == inline_kind::text)
            {
                out.append(run.text);
            }
            else if (run.kind == inline_kind::image)
            {
                if (!run.alt.empty())
                {
                    out.append(run.alt);
                }
            }
            else
            {
                out.append(plain_text_of(run.children));
            }
        }
        return out;
    }

    std::expected<fb2_document, std::string> parse_fb2(const std::span<const std::byte>   raw_bytes,
                                                       const fb2_fallback_metadata& fallback)
    {
        if (raw_bytes.empty())
        {
            return std::unexpected{"FB2 input is empty"};
        }

        auto unpacked = maybe_unpack_fb2_zip(raw_bytes);
        if (!unpacked)
        {
            return std::unexpected{unpacked.error()};
        }

        const std::span<const std::byte> fb2_bytes =
            unpacked->has_value() ? std::span<const std::byte>{**unpacked} : raw_bytes;

        std::string xml_utf8 = sanitize_xml_utf8(normalize_to_utf8(fb2_bytes));

        pugi::xml_document xml;
        const auto         result = xml.load_buffer_inplace(xml_utf8.data(),
                                                            xml_utf8.size(),
                                                            pugi::parse_default | pugi::parse_ws_pcdata,
                                                            pugi::encoding_utf8);

        pugi::xml_node root = find_child_local(xml, "FictionBook");
        if (!root)
        {
            // Even on partial parse errors in slightly malformed wild FB2s, pugixml builds the DOM up
            // to the error; only fail if no <FictionBook> root exists at all.
            return std::unexpected{std::format("invalid FB2 XML: {}", result.description())};
        }

        fb2_document doc;

        // 1. Metadata (<description>).
        if (const auto desc = find_child_local(root, "description"))
        {
            if (const auto ti = find_child_local(desc, "title-info"))
            {
                if (const auto bt = find_child_local(ti, "book-title"))
                {
                    doc.meta.title = trim_ascii(collapse_ascii_ws(collect_text_all(bt)));
                }

                for (const auto child : ti.children())
                {
                    if (child.type() != pugi::node_element)
                    {
                        continue;
                    }
                    const auto tag = local_name(child.name());
                    if (ascii_equal_ci(tag, "author"))
                    {
                        if (auto name = parse_author_name(child); !name.empty())
                        {
                            doc.meta.authors.push_back(std::move(name));
                        }
                    }
                    else if (ascii_equal_ci(tag, "genre"))
                    {
                        if (auto g = trim_ascii(collect_text_all(child)); !g.empty())
                        {
                            doc.meta.genres.push_back(std::move(g));
                        }
                    }
                    else if (ascii_equal_ci(tag, "lang") && doc.meta.lang.empty())
                    {
                        doc.meta.lang = trim_ascii(collect_text_all(child));
                    }
                    else if (ascii_equal_ci(tag, "date") && doc.meta.date.empty())
                    {
                        doc.meta.date = trim_ascii(get_attr_local(child, "value"));
                        if (doc.meta.date.empty())
                        {
                            doc.meta.date = trim_ascii(collect_text_all(child));
                        }
                    }
                    else if (ascii_equal_ci(tag, "sequence") && doc.meta.series.empty())
                    {
                        doc.meta.series       = trim_ascii(get_attr_local(child, "name"));
                        doc.meta.series_index = trim_ascii(get_attr_local(child, "number"));
                    }
                    else if (ascii_equal_ci(tag, "annotation") && doc.meta.annotation.empty())
                    {
                        doc.meta.annotation = parse_block_list(child);
                    }
                    else if (ascii_equal_ci(tag, "coverpage"))
                    {
                        for (const auto img : child.children())
                        {
                            if (img.type() == pugi::node_element && ascii_equal_ci(local_name(img.name()), "image"))
                            {
                                auto href = get_attr_local(img, "href");
                                if (!href.empty() && href.front() == '#')
                                {
                                    href.erase(0, 1);
                                }
                                if (!href.empty())
                                {
                                    doc.meta.cover_ids.push_back(std::move(href));
                                }
                            }
                        }
                    }
                }
            }

            if (const auto di = find_child_local(desc, "document-info"))
            {
                if (const auto id_node = find_child_local(di, "id"))
                {
                    doc.meta.id = trim_ascii(collapse_ascii_ws(collect_text_all(id_node)));
                }
            }

            if (const auto pi = find_child_local(desc, "publish-info"))
            {
                if (const auto isbn_node = find_child_local(pi, "isbn"))
                {
                    doc.meta.isbn = trim_ascii(collect_text_all(isbn_node));
                }
            }
        }

        // Apply INPX fallback metadata where FB2 fields are absent.
        if (doc.meta.title.empty()) doc.meta.title = fallback.title;
        if (doc.meta.authors.empty()) doc.meta.authors = fallback.authors;
        if (doc.meta.genres.empty()) doc.meta.genres = fallback.genres;
        if (doc.meta.series.empty())
        {
            doc.meta.series       = fallback.series;
            doc.meta.series_index = fallback.series_index;
        }
        if (doc.meta.date.empty()) doc.meta.date = fallback.date;
        if (doc.meta.lang.empty()) doc.meta.lang = fallback.lang;
        if (doc.meta.id.empty())
        {
            doc.meta.id = !doc.meta.isbn.empty() ? doc.meta.isbn : fallback.id;
        }

        // 2. Bodies (main body, additional content bodies, and notes/comments bodies).
        for (const auto child : root.children())
        {
            if (child.type() != pugi::node_element || !ascii_equal_ci(local_name(child.name()), "body"))
            {
                continue;
            }

            const std::string body_name = ascii_lower(trim_ascii(get_attr_local(child, "name")));
            const bool        is_notes  = (body_name == "notes" || body_name == "comments");

            fb2_body body;

            for (const auto bchild : child.children())
            {
                if (bchild.type() != pugi::node_element)
                {
                    continue;
                }
                const auto tag = local_name(bchild.name());
                if (ascii_equal_ci(tag, "title"))
                {
                    parse_title_node(bchild, body.title_lines, body.title_blocks);
                }
                else if (ascii_equal_ci(tag, "section"))
                {
                    auto sec = parse_section(bchild);
                    if (is_notes)
                    {
                        collect_notes_from_section(sec, doc);
                    }
                    else
                    {
                        body.sections.push_back(std::move(sec));
                    }
                }
                else if (!is_notes)
                {
                    parse_single_block(bchild, body.preamble);
                }
            }

            if (!is_notes)
            {
                doc.bodies.push_back(std::move(body));
            }
        }

        // 3. Binaries (<binary id="..." content-type="...">).
        size_t total_binary_bytes = 0;
        size_t binary_seq         = 0;

        for (const auto child : root.children())
        {
            if (child.type() != pugi::node_element || !ascii_equal_ci(local_name(child.name()), "binary"))
            {
                continue;
            }

            const std::string id = trim_ascii(get_attr_local(child, "id"));
            if (id.empty() || doc.binary_index.contains(id) || doc.binary_index_ci.contains(ascii_lower(id)))
            {
                continue;
            }

            const std::string encoded = collect_direct_pcdata_cdata(child);
            if (encoded.empty())
            {
                continue;
            }

            const size_t remaining = total_binary_bytes < max_total_binaries ? max_total_binaries - total_binary_bytes : 0;
            const size_t limit     = std::min(max_single_binary, remaining);
            if (limit == 0)
            {
                break;
            }

            auto decoded = decode_base64(encoded, limit);
            if (decoded.empty())
            {
                continue;
            }

            total_binary_bytes += decoded.size();
            const auto [mime, ext] = detect_media_type(decoded, get_attr_local(child, "content-type"));

            ++binary_seq;
            fb2_binary bin;
            bin.id         = id;
            bin.media_type = mime;
            bin.filename   = std::format("img{:03}.{}", binary_seq, ext);
            bin.data       = std::move(decoded);

            const size_t idx = doc.binaries.size();
            doc.binary_index.emplace(bin.id, idx);
            doc.binary_index_ci.emplace(ascii_lower(bin.id), idx);
            doc.binaries.push_back(std::move(bin));
        }

        return doc;
    }
}
