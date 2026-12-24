#include "pch.hpp"

#include "json_lite.hpp"

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>

namespace litrealm
{
    const json_value* json_value::find(const std::string_view key) const noexcept
    {
        const auto* obj = as_object();
        if (!obj)
        {
            return nullptr;
        }
        for (const auto& [k, v] : *obj)
        {
            if (k == key)
            {
                return &v;
            }
        }
        return nullptr;
    }

    namespace
    {
        constexpr size_t max_json_depth = 64;

        void append_utf8_cp(std::string& out, const uint32_t cp)
        {
            if (cp <= 0x7Fu)
            {
                out.push_back(static_cast<char>(cp));
            }
            else if (cp <= 0x7FFu)
            {
                out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            else if (cp <= 0xFFFFu)
            {
                out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            else if (cp <= 0x10FFFFu)
            {
                out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
        }

        struct parser
        {
            std::string_view src;
            size_t           pos{};

            void skip_ws() noexcept
            {
                while (pos < src.size())
                {
                    const char c = src[pos];
                    if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                    {
                        ++pos;
                    }
                    else
                    {
                        break;
                    }
                }
            }

            std::expected<uint16_t, std::string> parse_hex4()
            {
                if (pos + 4 > src.size())
                {
                    return std::unexpected{"unexpected end of string in \\u escape"};
                }
                uint16_t val = 0;
                for (int i = 0; i < 4; ++i)
                {
                    const char c = src[pos++];
                    val <<= 4;
                    if (c >= '0' && c <= '9')      val |= static_cast<uint16_t>(c - '0');
                    else if (c >= 'a' && c <= 'f') val |= static_cast<uint16_t>(c - 'a' + 10);
                    else if (c >= 'A' && c <= 'F') val |= static_cast<uint16_t>(c - 'A' + 10);
                    else return std::unexpected{"invalid hex digit in \\u escape"};
                }
                return val;
            }

            std::expected<std::string, std::string> parse_string()
            {
                if (pos >= src.size() || src[pos] != '"')
                {
                    return std::unexpected{"expected '\"'"};
                }
                ++pos;
                std::string out;

                while (pos < src.size())
                {
                    const unsigned char c = static_cast<unsigned char>(src[pos++]);
                    if (c == '"')
                    {
                        return out;
                    }
                    if (c < 0x20u)
                    {
                        return std::unexpected{"unescaped control character in JSON string"};
                    }
                    if (c != '\\')
                    {
                        out.push_back(static_cast<char>(c));
                        continue;
                    }
                    if (pos >= src.size())
                    {
                        return std::unexpected{"unterminated escape sequence"};
                    }
                    const char esc = src[pos++];
                    switch (esc)
                    {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u':
                    {
                        const auto hi = parse_hex4();
                        if (!hi) return std::unexpected{hi.error()};
                        uint32_t cp = *hi;
                        if (cp >= 0xD800u && cp <= 0xDBFFu)
                        {
                            if (pos + 2 > src.size() || src[pos] != '\\' || src[pos + 1] != 'u')
                            {
                                return std::unexpected{"missing low surrogate after high surrogate"};
                            }
                            pos += 2;
                            const auto lo = parse_hex4();
                            if (!lo) return std::unexpected{lo.error()};
                            if (*lo < 0xDC00u || *lo > 0xDFFFu)
                            {
                                return std::unexpected{"invalid low surrogate"};
                            }
                            cp = 0x10000u + (((cp - 0xD800u) << 10) | (*lo - 0xDC00u));
                        }
                        else if (cp >= 0xDC00u && cp <= 0xDFFFu)
                        {
                            return std::unexpected{"unexpected lone low surrogate"};
                        }
                        append_utf8_cp(out, cp);
                        break;
                    }
                    default:
                        return std::unexpected{"invalid escape sequence in JSON string"};
                    }
                }
                return std::unexpected{"unterminated JSON string"};
            }

            std::expected<json_value, std::string> parse_number()
            {
                const size_t start = pos;
                if (pos < src.size() && src[pos] == '-')
                {
                    ++pos;
                }
                if (pos >= src.size())
                {
                    return std::unexpected{"invalid JSON number"};
                }
                if (src[pos] == '0')
                {
                    ++pos;
                }
                else if (src[pos] >= '1' && src[pos] <= '9')
                {
                    while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
                }
                else
                {
                    return std::unexpected{"invalid JSON number"};
                }

                bool is_float = false;
                if (pos < src.size() && src[pos] == '.')
                {
                    is_float = true;
                    ++pos;
                    if (pos >= src.size() || src[pos] < '0' || src[pos] > '9')
                    {
                        return std::unexpected{"invalid fractional JSON number"};
                    }
                    while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
                }
                if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E'))
                {
                    is_float = true;
                    ++pos;
                    if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) ++pos;
                    if (pos >= src.size() || src[pos] < '0' || src[pos] > '9')
                    {
                        return std::unexpected{"invalid exponent in JSON number"};
                    }
                    while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
                }

                const std::string_view token = src.substr(start, pos - start);
                if (!is_float)
                {
                    int64_t    iv{};
                    const auto res = std::from_chars(token.data(), token.data() + token.size(), iv);
                    if (res.ec == std::errc{} && res.ptr == token.data() + token.size())
                    {
                        return json_value{iv};
                    }
                }

                std::string tmp{token};
                char*       endptr = nullptr;
                const double dv    = std::strtod(tmp.c_str(), &endptr);
                if (endptr != tmp.c_str() + tmp.size() || !std::isfinite(dv))
                {
                    return std::unexpected{"number out of range"};
                }
                return json_value{dv};
            }

            std::expected<json_value, std::string> parse_value(const size_t depth)
            {
                if (depth > max_json_depth)
                {
                    return std::unexpected{"JSON nesting depth limit exceeded"};
                }

                skip_ws();
                if (pos >= src.size())
                {
                    return std::unexpected{"unexpected end of JSON input"};
                }

                const char c = src[pos];
                if (c == '"')
                {
                    auto s = parse_string();
                    if (!s) return std::unexpected{s.error()};
                    return json_value{std::move(*s)};
                }
                if (c == '{')
                {
                    ++pos;
                    json_value::object_t obj;
                    skip_ws();
                    if (pos < src.size() && src[pos] == '}')
                    {
                        ++pos;
                        return json_value{std::move(obj)};
                    }
                    for (;;)
                    {
                        skip_ws();
                        auto key = parse_string();
                        if (!key) return std::unexpected{key.error()};
                        skip_ws();
                        if (pos >= src.size() || src[pos] != ':')
                        {
                            return std::unexpected{"expected ':' after object key"};
                        }
                        ++pos;
                        auto val = parse_value(depth + 1);
                        if (!val) return std::unexpected{val.error()};
                        obj.emplace_back(std::move(*key), std::move(*val));
                        skip_ws();
                        if (pos < src.size() && src[pos] == ',')
                        {
                            ++pos;
                            continue;
                        }
                        if (pos < src.size() && src[pos] == '}')
                        {
                            ++pos;
                            return json_value{std::move(obj)};
                        }
                        return std::unexpected{"expected ',' or '}' in JSON object"};
                    }
                }
                if (c == '[')
                {
                    ++pos;
                    json_value::array_t arr;
                    skip_ws();
                    if (pos < src.size() && src[pos] == ']')
                    {
                        ++pos;
                        return json_value{std::move(arr)};
                    }
                    for (;;)
                    {
                        auto val = parse_value(depth + 1);
                        if (!val) return std::unexpected{val.error()};
                        arr.push_back(std::move(*val));
                        skip_ws();
                        if (pos < src.size() && src[pos] == ',')
                        {
                            ++pos;
                            continue;
                        }
                        if (pos < src.size() && src[pos] == ']')
                        {
                            ++pos;
                            return json_value{std::move(arr)};
                        }
                        return std::unexpected{"expected ',' or ']' in JSON array"};
                    }
                }
                if (src.substr(pos, 4) == "true")
                {
                    pos += 4;
                    return json_value{true};
                }
                if (src.substr(pos, 5) == "false")
                {
                    pos += 5;
                    return json_value{false};
                }
                if (src.substr(pos, 4) == "null")
                {
                    pos += 4;
                    return json_value{nullptr};
                }
                if (c == '-' || (c >= '0' && c <= '9'))
                {
                    return parse_number();
                }
                return std::unexpected{"unexpected token in JSON"};
            }
        };

        void write_escaped_string(std::string& out, const std::string_view s)
        {
            out.push_back('"');
            for (const unsigned char c : s)
            {
                switch (c)
                {
                case '"':  out.append("\\\""); break;
                case '\\': out.append("\\\\"); break;
                case '\b': out.append("\\b"); break;
                case '\f': out.append("\\f"); break;
                case '\n': out.append("\\n"); break;
                case '\r': out.append("\\r"); break;
                case '\t': out.append("\\t"); break;
                default:
                    if (c < 0x20u)
                    {
                        out.append(std::format("\\u{:04x}", static_cast<unsigned>(c)));
                    }
                    else
                    {
                        out.push_back(static_cast<char>(c));
                    }
                    break;
                }
            }
            out.push_back('"');
        }

        void write_value(std::string& out, const json_value& value, const bool pretty, const size_t indent)
        {
            auto write_indent = [&](const size_t n)
            {
                if (pretty)
                {
                    out.append(n * 2, ' ');
                }
            };

            if (value.is_null())
            {
                out.append("null");
            }
            else if (const bool* b = value.as_bool())
            {
                out.append(*b ? "true" : "false");
            }
            else if (const int64_t* iv = value.as_int())
            {
                out.append(std::to_string(*iv));
            }
            else if (const double* dv = value.as_double())
            {
                if (std::isfinite(*dv))
                {
                    out.append(std::format("{:.15g}", *dv));
                }
                else
                {
                    out.append("null");
                }
            }
            else if (const std::string* s = value.as_string())
            {
                write_escaped_string(out, *s);
            }
            else if (const auto* arr = value.as_array())
            {
                if (arr->empty())
                {
                    out.append("[]");
                    return;
                }
                out.push_back('[');
                if (pretty) out.push_back('\n');
                for (size_t i = 0; i < arr->size(); ++i)
                {
                    if (i > 0)
                    {
                        out.push_back(',');
                        if (pretty) out.push_back('\n');
                    }
                    write_indent(indent + 1);
                    write_value(out, (*arr)[i], pretty, indent + 1);
                }
                if (pretty) out.push_back('\n');
                write_indent(indent);
                out.push_back(']');
            }
            else if (const auto* obj = value.as_object())
            {
                if (obj->empty())
                {
                    out.append("{}");
                    return;
                }
                out.push_back('{');
                if (pretty) out.push_back('\n');
                for (size_t i = 0; i < obj->size(); ++i)
                {
                    if (i > 0)
                    {
                        out.push_back(',');
                        if (pretty) out.push_back('\n');
                    }
                    write_indent(indent + 1);
                    write_escaped_string(out, (*obj)[i].first);
                    out.append(pretty ? ": " : ":");
                    write_value(out, (*obj)[i].second, pretty, indent + 1);
                }
                if (pretty) out.push_back('\n');
                write_indent(indent);
                out.push_back('}');
            }
        }
    }

    std::expected<json_value, std::string> parse_json(const std::string_view input)
    {
        parser p{input, 0};
        // Skip optional UTF-8 BOM.
        if (input.size() >= 3 && static_cast<unsigned char>(input[0]) == 0xEF
            && static_cast<unsigned char>(input[1]) == 0xBB && static_cast<unsigned char>(input[2]) == 0xBF)
        {
            p.pos = 3;
        }

        auto val = p.parse_value(0);
        if (!val)
        {
            return val;
        }
        p.skip_ws();
        if (p.pos != input.size())
        {
            return std::unexpected{"unexpected trailing content after JSON value"};
        }
        return val;
    }

    std::string serialize_json(const json_value& value, const bool pretty)
    {
        std::string out;
        out.reserve(256);
        write_value(out, value, pretty, 0);
        if (pretty)
        {
            out.push_back('\n');
        }
        return out;
    }
}
