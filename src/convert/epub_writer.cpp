#include "convert/epub_writer.hpp"

#include "convert/zip_writer.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace litrealm::convert
{
    namespace
    {
        constexpr size_t section_split_threshold_bytes = 120 * 1024;

        constexpr char to_ascii_lower(const unsigned char c) noexcept
        {
            return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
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

        std::string xml_escape(const std::string_view text)
        {
            std::string out;
            out.reserve(text.size() + 16);
            for (const unsigned char c : text)
            {
                if (c < 0x20 && c != '\t' && c != '\r' && c != '\n')
                {
                    continue;
                }
                switch (c)
                {
                case '&':  out.append("&amp;"); break;
                case '<':  out.append("&lt;"); break;
                case '>':  out.append("&gt;"); break;
                case '"':  out.append("&quot;"); break;
                case '\'': out.append("&#39;"); break;
                default:   out.push_back(static_cast<char>(c)); break;
                }
            }
            return out;
        }

        std::string join_strings(const std::span<const std::string> items, const std::string_view sep)
        {
            std::string out;
            for (size_t i = 0; i < items.size(); ++i)
            {
                if (i > 0) out.append(sep);
                out.append(items[i]);
            }
            return out;
        }

        std::string strip_hash(std::string_view s)
        {
            if (!s.empty() && s.front() == '#')
            {
                s.remove_prefix(1);
            }
            return std::string{s};
        }

        bool is_external_href(const std::string_view href) noexcept
        {
            return href.starts_with("http://") || href.starts_with("https://") || href.starts_with("mailto:");
        }

        // Normalizes FB2 language tags (often 3-letter ISO 639-2 or empty) to valid non-empty BCP 47.
        std::string normalize_bcp47_lang(const std::string_view raw)
        {
            std::string s = ascii_lower(raw);
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
            std::ranges::replace(s, '_', '-');

            struct lang_map
            {
                std::string_view iso3;
                std::string_view iso2;
            };
            static constexpr auto map = std::to_array<lang_map>({
                {"rus", "ru"}, {"eng", "en"}, {"ukr", "uk"}, {"bel", "be"},
                {"deu", "de"}, {"ger", "de"}, {"fra", "fr"}, {"fre", "fr"},
                {"spa", "es"}, {"ita", "it"}, {"pol", "pl"}, {"ces", "cs"},
                {"cze", "cs"}, {"zho", "zh"}, {"chi", "zh"}, {"jpn", "ja"},
                {"dut", "nl"}, {"nld", "nl"}, {"gre", "el"}, {"ell", "el"},
                {"rum", "ro"}, {"ron", "ro"}, {"slo", "sk"}, {"slk", "sk"},
                {"por", "pt"}, {"swe", "sv"}, {"nor", "no"}, {"dan", "da"},
                {"fin", "fi"}, {"hun", "hu"}, {"bul", "bg"}, {"srp", "sr"},
                {"hrv", "hr"}, {"tur", "tr"}, {"ara", "ar"}, {"heb", "he"},
                {"kor", "ko"}, {"lat", "la"}, {"arm", "hy"}, {"hye", "hy"},
                {"geo", "ka"}, {"kat", "ka"}, {"lit", "lt"}, {"lav", "lv"},
                {"est", "et"},
            });

            const auto  dash = s.find('-');
            std::string primary = dash == std::string::npos ? s : s.substr(0, dash);
            std::string rest    = dash == std::string::npos ? std::string{} : s.substr(dash);

            for (const auto& entry : map)
            {
                if (primary == entry.iso3)
                {
                    primary = std::string{entry.iso2};
                    break;
                }
            }

            const bool primary_ok = (primary.size() == 2 || primary.size() == 3)
                                    && std::ranges::all_of(primary, [](const char c) { return c >= 'a' && c <= 'z'; });
            if (!primary_ok)
            {
                return "und";
            }

            if (rest.empty())
            {
                return primary;
            }

            // Validate every '-' separated subtag (1..8 ASCII alnum chars, no empty subtags like "ru-" or "ru--ru").
            size_t pos = 0;
            while (pos < rest.size())
            {
                if (rest[pos] != '-')
                {
                    return primary;
                }
                ++pos;
                const size_t sub_start = pos;
                while (pos < rest.size() && rest[pos] != '-')
                {
                    const unsigned char c = static_cast<unsigned char>(rest[pos]);
                    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
                    {
                        return primary;
                    }
                    ++pos;
                }
                const size_t sub_len = pos - sub_start;
                if (sub_len == 0 || sub_len > 8)
                {
                    return primary;
                }
            }

            return primary + rest;
        }

        // Normalizes free-form FB2 dates into OPF-compliant YYYY, YYYY-MM, or YYYY-MM-DD (or empty if invalid).
        std::string normalize_opf_date(const std::string_view raw)
        {
            auto is_digit = [](const char c) noexcept { return c >= '0' && c <= '9'; };
            auto parse_digits = [&](const size_t pos, const size_t count) noexcept -> int
            {
                if (pos + count > raw.size()) return -1;
                int v = 0;
                for (size_t i = 0; i < count; ++i)
                {
                    if (!is_digit(raw[pos + i])) return -1;
                    v = v * 10 + (raw[pos + i] - '0');
                }
                return v;
            };
            auto has_digit_after = [&](const size_t end_pos) noexcept -> bool
            {
                return end_pos < raw.size() && is_digit(raw[end_pos]);
            };

            size_t start = 0;
            while (start < raw.size() && (raw[start] == ' ' || raw[start] == '\t')) ++start;
            const int year = parse_digits(start, 4);
            if (year < 1 || year > 9999 || has_digit_after(start + 4))
            {
                return {};
            }

            if (start + 7 <= raw.size() && raw[start + 4] == '-')
            {
                const int month = parse_digits(start + 5, 2);
                if (month >= 1 && month <= 12 && !has_digit_after(start + 7))
                {
                    if (start + 7 == raw.size() || raw[start + 7] != '-')
                    {
                        return std::format("{:04}-{:02}", year, month);
                    }
                    if (start + 10 <= raw.size())
                    {
                        const int day = parse_digits(start + 8, 2);
                        if (day >= 1 && day <= 31 && !has_digit_after(start + 10))
                        {
                            const std::chrono::year_month_day ymd{
                                std::chrono::year{year},
                                std::chrono::month{static_cast<unsigned>(month)},
                                std::chrono::day{static_cast<unsigned>(day)},
                            };
                            if (ymd.ok())
                            {
                                return std::format("{:04}-{:02}-{:02}", year, month, day);
                            }
                        }
                    }
                    return std::format("{:04}", year);
                }
            }

            return std::format("{:04}", year);
        }

        std::string sanitize_single_line_meta(const std::string_view raw)
        {
            std::string out;
            out.reserve(raw.size());
            bool prev_space = true;
            for (const unsigned char c : raw)
            {
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                {
                    if (!prev_space)
                    {
                        out.push_back(' ');
                        prev_space = true;
                    }
                }
                else if (c >= 0x20)
                {
                    out.push_back(static_cast<char>(c));
                    prev_space = false;
                }
            }
            if (!out.empty() && out.back() == ' ')
            {
                out.pop_back();
            }
            return out;
        }

        // Thread-safe UTC ISO-8601 timestamp (never uses std::gmtime).
        std::string utc_timestamp_iso8601()
        {
            const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
            return std::format("{:%Y-%m-%dT%H:%M:%SZ}", now);
        }

        bool is_supported_image_mime(const std::string_view mime, const bool is_epub3) noexcept
        {
            if (mime == "image/jpeg" || mime == "image/png" || mime == "image/gif" || mime == "image/svg+xml")
            {
                return true;
            }
            return is_epub3 && mime == "image/webp";
        }

        // Produces a valid XML NCName starting with `prefix` (safe for XHTML 1.1 ID and OPF ID).
        std::string make_ncname(const std::string_view prefix, const std::string_view raw)
        {
            std::string out{prefix};
            out.reserve(prefix.size() + raw.size());
            for (const unsigned char c : raw)
            {
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')
                {
                    out.push_back(static_cast<char>(c));
                }
                else
                {
                    out.push_back('_');
                }
            }
            return out;
        }

        // Estimate rendered text weight of a section tree to decide whether to split large wrapper sections.
        size_t estimate_inlines_bytes(const std::span<const fb2_inline> runs)
        {
            size_t total = 0;
            for (const auto& r : runs)
            {
                total += r.text.size() + 8;
                total += estimate_inlines_bytes(r.children);
            }
            return total;
        }

        size_t estimate_blocks_bytes(const std::span<const fb2_block> blocks)
        {
            size_t total = 0;
            for (const auto& b : blocks)
            {
                total += estimate_inlines_bytes(b.inlines) + 16;
                total += estimate_blocks_bytes(b.children);
                total += estimate_blocks_bytes(b.poem_title);
                total += estimate_blocks_bytes(b.poem_epigraphs);
                total += estimate_blocks_bytes(b.poem_tail);
                for (const auto& st : b.stanzas)
                {
                    for (const auto& v : st.lines)
                    {
                        total += estimate_inlines_bytes(v) + 12;
                    }
                }
                for (const auto& row : b.rows)
                {
                    for (const auto& cell : row.cells)
                    {
                        total += estimate_inlines_bytes(cell.inlines) + 16;
                    }
                }
            }
            return total;
        }

        size_t estimate_section_bytes(const fb2_section& sec)
        {
            size_t total = estimate_blocks_bytes(sec.title_blocks) + estimate_blocks_bytes(sec.blocks);
            for (const auto& sub : sec.subsections)
            {
                total += estimate_section_bytes(sub);
            }
            return total;
        }

        struct toc_entry
        {
            std::string            title;
            std::string            href; // Relative to OEBPS/ (e.g. "text/ch001.xhtml" or "text/ch001.xhtml#sec_2")
            std::vector<toc_entry> children;
        };

        struct chapter_unit
        {
            std::string                      file_name;   // e.g. "ch001.xhtml" (under OEBPS/text/)
            std::string                      manifest_id; // e.g. "ch001"
            std::string                      page_title;
            int                              base_heading_level{1};
            std::string                      section_id; // Optional outer FB2 id
            std::vector<fb2_block>          title_blocks;
            std::vector<fb2_block>          blocks;
            std::vector<const fb2_section*> inline_subsections; // Small subsections kept in this file
        };

        struct id_target
        {
            std::string file_name; // Relative to OEBPS/text/ (e.g. "ch001.xhtml" or "notes.xhtml")
            std::string xml_id;    // Valid NCName inside `file_name`
        };

        struct backlink_ref
        {
            std::string file_name;
            std::string ref_id;
        };

        struct kobo_state
        {
            size_t para{0};
            size_t seg{0};

            void next_para() noexcept
            {
                ++para;
                seg = 0;
            }

            std::string next_span_id()
            {
                if (para == 0)
                {
                    para = 1;
                }
                ++seg;
                return std::format("kobo.{}.{}", para, seg);
            }
        };

        bool is_all_ascii_space(const std::string_view sv) noexcept
        {
            return std::ranges::all_of(sv, [](const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; });
        }

        // Splits a UTF-8 text leaf into sentence segments while preserving every byte (including whitespace).
        std::vector<std::string_view> split_kobo_sentences(const std::string_view text)
        {
            std::vector<std::string_view> segments;
            if (text.empty())
            {
                return segments;
            }

            auto match_ellipsis = [&](const size_t pos) noexcept -> size_t
            {
                if (pos + 2 < text.size() && static_cast<unsigned char>(text[pos]) == 0xE2
                    && static_cast<unsigned char>(text[pos + 1]) == 0x80
                    && static_cast<unsigned char>(text[pos + 2]) == 0xA6)
                {
                    return 3;
                }
                return 0;
            };

            auto match_closing_quote = [&](const size_t pos) noexcept -> size_t
            {
                if (pos >= text.size()) return 0;
                const unsigned char c = static_cast<unsigned char>(text[pos]);
                if (c == '"' || c == '\'' || c == ')' || c == ']') return 1;
                if (pos + 1 < text.size() && c == 0xC2 && static_cast<unsigned char>(text[pos + 1]) == 0xBB) return 2; // »
                if (pos + 2 < text.size() && c == 0xE2 && static_cast<unsigned char>(text[pos + 1]) == 0x80)
                {
                    const unsigned char b2 = static_cast<unsigned char>(text[pos + 2]);
                    if (b2 == 0x9D || b2 == 0x99) return 3; // ” ’
                }
                return 0;
            };

            auto match_space = [&](const size_t pos) noexcept -> size_t
            {
                if (pos >= text.size()) return 0;
                const unsigned char c = static_cast<unsigned char>(text[pos]);
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') return 1;
                if (pos + 1 < text.size() && c == 0xC2 && static_cast<unsigned char>(text[pos + 1]) == 0xA0) return 2; // NBSP
                return 0;
            };

            size_t seg_start = 0;
            size_t pos       = 0;

            while (pos < text.size())
            {
                size_t term_len = 0;
                if (text[pos] == '.' || text[pos] == '!' || text[pos] == '?')
                {
                    term_len = 1;
                }
                else
                {
                    term_len = match_ellipsis(pos);
                }

                if (term_len == 0)
                {
                    ++pos;
                    continue;
                }

                // Consume consecutive terminators (e.g. "...", "?!").
                size_t end = pos + term_len;
                while (end < text.size())
                {
                    if (text[end] == '.' || text[end] == '!' || text[end] == '?')
                    {
                        ++end;
                    }
                    else if (const size_t el = match_ellipsis(end); el > 0)
                    {
                        end += el;
                    }
                    else
                    {
                        break;
                    }
                }

                // Consume trailing closing quotes/brackets.
                while (const size_t ql = match_closing_quote(end))
                {
                    end += ql;
                }

                // Must be followed by whitespace and then more non-whitespace text to split here.
                const size_t ws_start = end;
                while (const size_t sl = match_space(end))
                {
                    end += sl;
                }

                if (end > ws_start && end < text.size())
                {
                    segments.push_back(text.substr(seg_start, end - seg_start));
                    seg_start = end;
                    pos       = end;
                }
                else
                {
                    pos = end;
                }
            }

            if (seg_start < text.size())
            {
                segments.push_back(text.substr(seg_start));
            }
            return segments;
        }

        constexpr std::string_view main_css =
            "body { margin: 1em; line-height: 1.45; }\n"
            "h1, h2, h3, h4, h5, h6 { text-align: center; font-weight: bold; margin: 1.2em 0 0.6em 0; page-break-after: avoid; }\n"
            "p { text-indent: 1.5em; margin: 0.25em 0; }\n"
            "p.no-indent, .title-page p, .epigraph p, .cite p, .poem p, .note p, .cover-wrap p { text-indent: 0; }\n"
            "p.subtitle { text-align: center; font-weight: bold; text-indent: 0; margin: 1em 0 0.5em 0; }\n"
            "p.text-author, p.poem-date { text-align: right; font-style: italic; text-indent: 0; margin: 0.3em 0 0.8em 0; }\n"
            ".empty-line { height: 1em; }\n"
            ".epigraph { margin: 0.8em 0 1em 25%; font-style: italic; }\n"
            ".cite { margin: 0.8em 1.5em; font-style: italic; }\n"
            ".poem { margin: 0.8em 0 0.8em 2em; }\n"
            ".stanza { margin: 0.6em 0; }\n"
            ".poem p.verse { text-indent: 0; margin: 0.1em 0; }\n"
            ".image-block { text-align: center; margin: 0.8em 0; }\n"
            ".image-block img, .cover-wrap img { max-width: 100%; height: auto; }\n"
            ".cover-wrap { text-align: center; margin: 0; padding: 0; }\n"
            ".title-page { text-align: center; margin-top: 1.5em; }\n"
            ".title-page .authors { font-size: 1.15em; margin: 0.6em 0; }\n"
            ".title-page .series { font-style: italic; margin: 0.4em 0; }\n"
            ".annotation { text-align: left; margin: 1.5em 0; padding-top: 0.8em; border-top: 1px solid #999; }\n"
            "table { border-collapse: collapse; margin: 0.8em auto; width: 100%; }\n"
            "th, td { border: 1px solid #888; padding: 0.3em 0.5em; text-align: left; }\n"
            "th { font-weight: bold; }\n"
            "a.noteref { vertical-align: super; font-size: 0.78em; text-decoration: none; }\n"
            ".note { margin: 0.8em 0; }\n"
            ".note-title { font-weight: bold; }\n"
            "ol.toc-list { list-style-type: none; padding-left: 1.2em; }\n";

        struct epub_builder
        {
            const fb2_document& doc;
            epub_variant        variant;
            bool                is_epub3{};
            bool                is_kepub{};
            std::string         lang;
            std::string         book_uid;
            std::string         book_title;
            const fb2_binary*   cover_binary{};

            std::vector<chapter_unit> chapters;
            std::vector<toc_entry>    toc_roots;

            // Global ID map from raw FB2 ID -> (file_name, unique valid NCName inside that file).
            std::unordered_map<std::string, id_target>                       global_ids;
            std::unordered_map<std::string, std::unordered_set<std::string>> used_ids_per_file;
            std::unordered_map<std::string, std::unordered_set<std::string>> emitted_ids_per_file;

            bool try_mark_emitted(const std::string& file_name, const std::string& xml_id)
            {
                return !xml_id.empty() && emitted_ids_per_file[file_name].insert(xml_id).second;
            }

            // Note metadata and backlinks collected while rendering chapters.
            std::vector<std::string>               note_xml_ids;
            std::vector<std::vector<backlink_ref>> note_backlinks;
            size_t                                 backlink_seq{0};

            // Maps each inline subsection pointer to its own newly registered FB2 xml_id (if it won registration)
            // and to its final assigned NCName anchor in its chapter file.
            std::unordered_map<const fb2_section*, std::string> subsection_owned_ids;
            std::unordered_map<const fb2_section*, std::string> subsection_anchor_ids;

            std::string allocate_unique_id(const std::string& file_name,
                                           const std::string_view prefix,
                                           const std::string_view raw_id)
            {
                auto& used = used_ids_per_file[file_name];
                std::string base = make_ncname(prefix, raw_id.empty() ? std::string_view{"x"} : raw_id);
                std::string id   = base;
                size_t      n    = 2;
                while (used.contains(id))
                {
                    id = std::format("{}_{}", base, n++);
                }
                used.insert(id);
                return id;
            }

            // Registers raw_id if unseen and returns the newly allocated xml_id (empty if already registered or empty).
            std::string register_fb2_id(const std::string& file_name, const std::string& raw_id)
            {
                if (raw_id.empty() || global_ids.contains(raw_id))
                {
                    return {};
                }
                const std::string xml_id = allocate_unique_id(file_name, "id_", raw_id);
                global_ids.emplace(raw_id, id_target{file_name, xml_id});
                return xml_id;
            }

            void register_inlines_ids(const std::string& file_name, const std::span<const fb2_inline> runs)
            {
                for (const auto& r : runs)
                {
                    if (r.kind == inline_kind::image)
                    {
                        const auto* bin = doc.find_binary(r.href);
                        if (bin && is_supported_image_mime(bin->media_type, is_epub3))
                        {
                            register_fb2_id(file_name, r.id);
                        }
                    }
                    else if (r.kind != inline_kind::text)
                    {
                        register_fb2_id(file_name, r.id);
                    }
                    register_inlines_ids(file_name, r.children);
                }
            }

            void register_blocks_ids(const std::string& file_name, const std::span<const fb2_block> blocks)
            {
                for (const auto& b : blocks)
                {
                    bool emit_block_id = true;
                    if (b.kind == block_kind::empty_line)
                    {
                        emit_block_id = false;
                    }
                    else if (b.kind == block_kind::image)
                    {
                        const auto* bin = doc.find_binary(b.href);
                        emit_block_id   = (bin != nullptr && is_supported_image_mime(bin->media_type, is_epub3));
                    }
                    else if (b.kind == block_kind::table)
                    {
                        emit_block_id = !b.rows.empty();
                    }

                    if (emit_block_id)
                    {
                        register_fb2_id(file_name, b.id);
                    }
                    register_inlines_ids(file_name, b.inlines);
                    register_blocks_ids(file_name, b.children);
                    register_blocks_ids(file_name, b.poem_title);
                    register_blocks_ids(file_name, b.poem_epigraphs);
                    register_blocks_ids(file_name, b.poem_tail);
                    for (const auto& st : b.stanzas)
                    {
                        register_blocks_ids(file_name, st.title);
                        register_blocks_ids(file_name, st.subtitles);
                        for (const auto& v : st.lines)
                        {
                            register_inlines_ids(file_name, v);
                        }
                    }
                    for (const auto& row : b.rows)
                    {
                        for (const auto& cell : row.cells)
                        {
                            register_fb2_id(file_name, cell.id);
                            register_inlines_ids(file_name, cell.inlines);
                        }
                    }
                }
            }

            void register_subsection_ids(const std::string& file_name, const fb2_section& sec)
            {
                if (std::string owned = register_fb2_id(file_name, sec.id); !owned.empty())
                {
                    subsection_owned_ids.emplace(&sec, std::move(owned));
                }
                register_blocks_ids(file_name, sec.title_blocks);
                register_blocks_ids(file_name, sec.blocks);
                for (const auto& sub : sec.subsections)
                {
                    register_subsection_ids(file_name, sub);
                }
            }

            std::string next_chapter_filename() const
            {
                return std::format("ch{:03}.xhtml", chapters.size() + 1);
            }

            std::string next_chapter_manifest_id() const
            {
                return std::format("ch{:03}", chapters.size() + 1);
            }

            void build_inline_toc(const std::string& file_name, const fb2_section& sec, std::vector<toc_entry>& parent_list)
            {
                std::string anchor;
                if (const auto it = subsection_owned_ids.find(&sec); it != subsection_owned_ids.end())
                {
                    anchor = it->second;
                }
                else
                {
                    anchor = allocate_unique_id(file_name, "sec_", std::to_string(subsection_anchor_ids.size() + 1));
                }
                subsection_anchor_ids.emplace(&sec, anchor);

                if (!sec.title_lines.empty())
                {
                    toc_entry entry;
                    entry.title = join_strings(sec.title_lines, " — ");
                    entry.href  = "text/" + file_name + "#" + anchor;
                    for (const auto& sub : sec.subsections)
                    {
                        build_inline_toc(file_name, sub, entry.children);
                    }
                    parent_list.push_back(std::move(entry));
                }
                else
                {
                    for (const auto& sub : sec.subsections)
                    {
                        build_inline_toc(file_name, sub, parent_list);
                    }
                }
            }

            void add_section_chapters(const fb2_section&      sec,
                                      const int               depth,
                                      const bool              sole_top_section,
                                      std::vector<toc_entry>& toc_target)
            {
                const bool has_subs  = !sec.subsections.empty();
                const size_t weight  = estimate_section_bytes(sec);
                const bool   split   = has_subs && (sole_top_section || weight > section_split_threshold_bytes || sec.blocks.empty());

                if (split)
                {
                    std::vector<toc_entry>* sub_toc_target = &toc_target;

                    if (!sec.title_blocks.empty() || !sec.blocks.empty() || !sec.id.empty())
                    {
                        chapter_unit ch;
                        ch.file_name          = next_chapter_filename();
                        ch.manifest_id        = next_chapter_manifest_id();
                        ch.page_title         = sec.title_lines.empty() ? book_title : join_strings(sec.title_lines, " — ");
                        ch.base_heading_level = std::clamp(depth, 1, 6);
                        ch.section_id         = sec.id;
                        ch.title_blocks       = sec.title_blocks;
                        ch.blocks             = sec.blocks;

                        register_fb2_id(ch.file_name, ch.section_id);
                        register_blocks_ids(ch.file_name, ch.title_blocks);
                        register_blocks_ids(ch.file_name, ch.blocks);

                        const std::string href = "text/" + ch.file_name;
                        chapters.push_back(std::move(ch));

                        if (!sec.title_lines.empty())
                        {
                            toc_target.push_back(toc_entry{
                                .title = join_strings(sec.title_lines, " — "),
                                .href  = href,
                            });
                            sub_toc_target = &toc_target.back().children;
                        }
                    }

                    const bool child_sole = (sec.subsections.size() == 1);
                    for (const auto& sub : sec.subsections)
                    {
                        add_section_chapters(sub, depth + 1, child_sole, *sub_toc_target);
                    }
                    return;
                }

                // Keep `sec` and its small subsections together in a single chapter XHTML file.
                chapter_unit ch;
                ch.file_name          = next_chapter_filename();
                ch.manifest_id        = next_chapter_manifest_id();
                ch.page_title         = sec.title_lines.empty() ? book_title : join_strings(sec.title_lines, " — ");
                ch.base_heading_level = std::clamp(depth, 1, 6);
                ch.section_id         = sec.id;
                ch.title_blocks       = sec.title_blocks;
                ch.blocks             = sec.blocks;
                for (const auto& sub : sec.subsections)
                {
                    ch.inline_subsections.push_back(&sub);
                }

                register_fb2_id(ch.file_name, ch.section_id);
                register_blocks_ids(ch.file_name, ch.title_blocks);
                register_blocks_ids(ch.file_name, ch.blocks);
                for (const auto* sub : ch.inline_subsections)
                {
                    register_subsection_ids(ch.file_name, *sub);
                }

                const std::string file_name = ch.file_name;
                chapters.push_back(std::move(ch));

                if (!sec.title_lines.empty())
                {
                    toc_entry entry;
                    entry.title = join_strings(sec.title_lines, " — ");
                    entry.href  = "text/" + file_name;
                    for (const auto& sub : sec.subsections)
                    {
                        build_inline_toc(file_name, sub, entry.children);
                    }
                    toc_target.push_back(std::move(entry));
                }
                else
                {
                    for (const auto& sub : sec.subsections)
                    {
                        build_inline_toc(file_name, sub, toc_target);
                    }
                }
            }

            void plan_chapters_and_ids()
            {
                register_blocks_ids("title.xhtml", doc.meta.annotation);

                // Pre-register note IDs (always valid XML NCNames prefixed with "fn_").
                note_xml_ids.resize(doc.notes.size());
                note_backlinks.resize(doc.notes.size());
                for (size_t i = 0; i < doc.notes.size(); ++i)
                {
                    const std::string xml_id = allocate_unique_id("notes.xhtml", "fn_", doc.notes[i].id);
                    note_xml_ids[i]          = xml_id;
                    global_ids.emplace(doc.notes[i].id, id_target{"notes.xhtml", xml_id});
                    register_blocks_ids("notes.xhtml", doc.notes[i].blocks);
                }

                for (size_t b_idx = 0; b_idx < doc.bodies.size(); ++b_idx)
                {
                    const auto& body = doc.bodies[b_idx];

                    // Body-level preamble (epigraphs/images or appendix title) becomes its own short chapter if non-empty.
                    const bool has_extra_body_title = (b_idx > 0 && !body.title_blocks.empty());
                    if (!body.preamble.empty() || has_extra_body_title)
                    {
                        chapter_unit ch;
                        ch.file_name          = next_chapter_filename();
                        ch.manifest_id        = next_chapter_manifest_id();
                        ch.page_title         = body.title_lines.empty() ? book_title : join_strings(body.title_lines, " — ");
                        ch.base_heading_level = 1;
                        if (has_extra_body_title)
                        {
                            ch.title_blocks = body.title_blocks;
                        }
                        ch.blocks = body.preamble;

                        register_blocks_ids(ch.file_name, ch.title_blocks);
                        register_blocks_ids(ch.file_name, ch.blocks);

                        const std::string href = "text/" + ch.file_name;
                        chapters.push_back(std::move(ch));

                        if (has_extra_body_title && !body.title_lines.empty())
                        {
                            toc_roots.push_back(toc_entry{
                                .title = join_strings(body.title_lines, " — "),
                                .href  = href,
                            });
                        }
                    }

                    const bool sole_top = (body.sections.size() == 1);
                    for (const auto& sec : body.sections)
                    {
                        add_section_chapters(sec, 1, sole_top, toc_roots);
                    }
                }

                // Fallback empty chapter so every EPUB has at least one spine content document.
                if (chapters.empty())
                {
                    chapter_unit ch;
                    ch.file_name   = "ch001.xhtml";
                    ch.manifest_id = "ch001";
                    ch.page_title  = book_title;
                    chapters.push_back(std::move(ch));
                }
            }

            std::string xhtml_header(const std::string_view title, const bool wrap_kepub_body) const
            {
                std::string out;
                out.append("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
                if (is_epub3)
                {
                    out.append("<!DOCTYPE html>\n");
                    out.append("<html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\" xml:lang=\"");
                    out.append(xml_escape(lang));
                    out.append("\" lang=\"");
                    out.append(xml_escape(lang));
                    out.append("\">\n<head>\n");
                    out.append("  <meta charset=\"UTF-8\"/>\n");
                }
                else
                {
                    out.append("<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.1//EN\" "
                               "\"http://www.w3.org/TR/xhtml11/DTD/xhtml11.dtd\">\n");
                    out.append("<html xmlns=\"http://www.w3.org/1999/xhtml\" xml:lang=\"");
                    out.append(xml_escape(lang));
                    out.append("\">\n<head>\n");
                    out.append("  <meta http-equiv=\"Content-Type\" content=\"application/xhtml+xml; charset=utf-8\"/>\n");
                }
                out.append("  <title>");
                out.append(xml_escape(title));
                out.append("</title>\n");
                out.append("  <link rel=\"stylesheet\" type=\"text/css\" href=\"../styles/main.css\"/>\n");
                out.append("</head>\n<body>\n");
                if (wrap_kepub_body && is_kepub)
                {
                    out.append("<div id=\"book-columns\"><div id=\"book-inner\">\n");
                }
                return out;
            }

            void append_xhtml_footer(std::string& out, const bool wrap_kepub_body) const
            {
                if (wrap_kepub_body && is_kepub)
                {
                    out.append("</div></div>\n");
                }
                out.append("</body>\n</html>\n");
            }

            std::string id_attr_for(const std::string& file_name, const std::string& raw_fb2_id)
            {
                if (raw_fb2_id.empty())
                {
                    return {};
                }
                if (const auto it = global_ids.find(raw_fb2_id);
                    it != global_ids.end() && it->second.file_name == file_name
                    && try_mark_emitted(file_name, it->second.xml_id))
                {
                    return " id=\"" + it->second.xml_id + "\"";
                }
                return {};
            }

            void render_inlines(const std::string&               file_name,
                                const std::span<const fb2_inline> runs,
                                std::string&                      out,
                                kobo_state*                       kobo        = nullptr,
                                const bool                        inside_link = false)
            {
                for (const auto& run : runs)
                {
                    const std::string id_attr = id_attr_for(file_name, run.id);

                    switch (run.kind)
                    {
                    case inline_kind::text:
                        if (kobo && !run.text.empty() && !is_all_ascii_space(run.text))
                        {
                            for (const auto seg : split_kobo_sentences(run.text))
                            {
                                out.append("<span class=\"koboSpan\" id=\"");
                                out.append(kobo->next_span_id());
                                out.append("\">");
                                out.append(xml_escape(seg));
                                out.append("</span>");
                            }
                        }
                        else
                        {
                            out.append(xml_escape(run.text));
                        }
                        break;
                    case inline_kind::strong:
                        out.append("<strong" + id_attr + ">");
                        render_inlines(file_name, run.children, out, kobo, inside_link);
                        out.append("</strong>");
                        break;
                    case inline_kind::emphasis:
                        out.append("<em" + id_attr + ">");
                        render_inlines(file_name, run.children, out, kobo, inside_link);
                        out.append("</em>");
                        break;
                    case inline_kind::strikethrough:
                        out.append("<del" + id_attr + ">");
                        render_inlines(file_name, run.children, out, kobo, inside_link);
                        out.append("</del>");
                        break;
                    case inline_kind::sub:
                        out.append("<sub" + id_attr + ">");
                        render_inlines(file_name, run.children, out, kobo, inside_link);
                        out.append("</sub>");
                        break;
                    case inline_kind::sup:
                        out.append("<sup" + id_attr + ">");
                        render_inlines(file_name, run.children, out, kobo, inside_link);
                        out.append("</sup>");
                        break;
                    case inline_kind::code:
                        out.append("<code" + id_attr + ">");
                        render_inlines(file_name, run.children, out, kobo, inside_link);
                        out.append("</code>");
                        break;
                    case inline_kind::style:
                        if (!id_attr.empty())
                        {
                            out.append("<span" + id_attr + ">");
                            render_inlines(file_name, run.children, out, kobo, inside_link);
                            out.append("</span>");
                        }
                        else
                        {
                            render_inlines(file_name, run.children, out, kobo, inside_link);
                        }
                        break;
                    case inline_kind::image:
                    {
                        const auto* bin = doc.find_binary(run.href);
                        if (bin && is_supported_image_mime(bin->media_type, is_epub3))
                        {
                            if (kobo)
                            {
                                out.append("<span class=\"koboSpan\" id=\"");
                                out.append(kobo->next_span_id());
                                out.append("\">");
                            }
                            out.append("<img" + id_attr + " src=\"../images/");
                            out.append(xml_escape(bin->filename));
                            out.append("\" alt=\"");
                            out.append(xml_escape(run.alt));
                            out.append("\"/>");
                            if (kobo)
                            {
                                out.append("</span>");
                            }
                        }
                        break;
                    }
                    case inline_kind::link:
                    {
                        if (inside_link)
                        {
                            // XHTML/HTML forbids nested <a> elements; flatten while preserving any target id.
                            if (!id_attr.empty())
                            {
                                out.append("<span" + id_attr + ">");
                                render_inlines(file_name, run.children, out, kobo, true);
                                out.append("</span>");
                            }
                            else
                            {
                                render_inlines(file_name, run.children, out, kobo, true);
                            }
                            break;
                        }

                        const std::string target_raw = strip_hash(run.href);
                        if (const auto note_it = doc.note_index.find(target_raw); note_it != doc.note_index.end())
                        {
                            const size_t      note_idx = note_it->second;
                            const std::string ref_id   = allocate_unique_id(file_name, "ref_", std::to_string(++backlink_seq));
                            note_backlinks[note_idx].push_back(backlink_ref{file_name, ref_id});

                            if (!id_attr.empty())
                            {
                                out.append("<span" + id_attr + "></span>");
                            }
                            out.append("<a id=\"");
                            out.append(ref_id);
                            out.append("\" class=\"noteref\"");
                            if (is_epub3)
                            {
                                out.append(" epub:type=\"noteref\"");
                            }
                            out.append(" href=\"notes.xhtml#");
                            out.append(note_xml_ids[note_idx]);
                            out.append("\">");
                            render_inlines(file_name, run.children, out, kobo, true);
                            out.append("</a>");
                        }
                        else if (const auto id_it = global_ids.find(target_raw); id_it != global_ids.end())
                        {
                            const std::string href =
                                id_it->second.file_name == file_name
                                    ? ("#" + id_it->second.xml_id)
                                    : (id_it->second.file_name + "#" + id_it->second.xml_id);
                            out.append("<a" + id_attr + " href=\"");
                            out.append(xml_escape(href));
                            out.append("\">");
                            render_inlines(file_name, run.children, out, kobo, true);
                            out.append("</a>");
                        }
                        else if (is_external_href(run.href))
                        {
                            out.append("<a" + id_attr + " href=\"");
                            out.append(xml_escape(run.href));
                            out.append("\">");
                            render_inlines(file_name, run.children, out, kobo, true);
                            out.append("</a>");
                        }
                        else
                        {
                            // Unresolved internal link: keep text (and any target id) without emitting a broken href.
                            if (!id_attr.empty())
                            {
                                out.append("<span" + id_attr + ">");
                                render_inlines(file_name, run.children, out, kobo, false);
                                out.append("</span>");
                            }
                            else
                            {
                                render_inlines(file_name, run.children, out, kobo, false);
                            }
                        }
                        break;
                    }
                    }
                }
            }

            void render_blocks(const std::string&              file_name,
                               const std::span<const fb2_block> blocks,
                               std::string&                     out,
                               kobo_state*                      kobo = nullptr)
            {
                for (const auto& b : blocks)
                {
                    const std::string id_attr = id_attr_for(file_name, b.id);

                    switch (b.kind)
                    {
                    case block_kind::empty_line:
                        out.append("<div class=\"empty-line\">&#160;</div>\n");
                        break;
                    case block_kind::paragraph:
                        if (kobo) kobo->next_para();
                        out.append("<p" + id_attr + ">");
                        render_inlines(file_name, b.inlines, out, kobo);
                        out.append("</p>\n");
                        break;
                    case block_kind::subtitle:
                        if (kobo) kobo->next_para();
                        out.append("<p" + id_attr + " class=\"subtitle\">");
                        render_inlines(file_name, b.inlines, out, kobo);
                        out.append("</p>\n");
                        break;
                    case block_kind::text_author:
                        if (kobo) kobo->next_para();
                        out.append("<p" + id_attr + " class=\"text-author\">");
                        render_inlines(file_name, b.inlines, out, kobo);
                        out.append("</p>\n");
                        break;
                    case block_kind::date:
                        if (kobo) kobo->next_para();
                        out.append("<p" + id_attr + " class=\"poem-date\">");
                        render_inlines(file_name, b.inlines, out, kobo);
                        out.append("</p>\n");
                        break;
                    case block_kind::image:
                    {
                        const auto* bin = doc.find_binary(b.href);
                        if (bin && is_supported_image_mime(bin->media_type, is_epub3))
                        {
                            out.append("<div" + id_attr + " class=\"image-block\">");
                            if (kobo)
                            {
                                kobo->next_para();
                                out.append("<span class=\"koboSpan\" id=\"");
                                out.append(kobo->next_span_id());
                                out.append("\">");
                            }
                            out.append("<img src=\"../images/");
                            out.append(xml_escape(bin->filename));
                            out.append("\" alt=\"");
                            out.append(xml_escape(b.alt));
                            out.append("\"/>");
                            if (kobo)
                            {
                                out.append("</span>");
                            }
                            out.append("</div>\n");
                        }
                        break;
                    }
                    case block_kind::epigraph:
                        out.append("<div" + id_attr + " class=\"epigraph\">\n");
                        render_blocks(file_name, b.children, out, kobo);
                        out.append("</div>\n");
                        break;
                    case block_kind::cite:
                    {
                        std::string inner;
                        render_blocks(file_name, b.children, inner, kobo);
                        if (!inner.empty())
                        {
                            out.append("<blockquote" + id_attr + " class=\"cite\">\n");
                            out.append(inner);
                            out.append("</blockquote>\n");
                        }
                        else if (!id_attr.empty())
                        {
                            out.append("<div" + id_attr + " class=\"cite\">&#160;</div>\n");
                        }
                        break;
                    }
                    case block_kind::poem:
                        out.append("<div" + id_attr + " class=\"poem\">\n");
                        render_blocks(file_name, b.poem_title, out, kobo);
                        render_blocks(file_name, b.poem_epigraphs, out, kobo);
                        for (const auto& stanza : b.stanzas)
                        {
                            out.append("<div class=\"stanza\">\n");
                            render_blocks(file_name, stanza.title, out, kobo);
                            render_blocks(file_name, stanza.subtitles, out, kobo);
                            for (const auto& verse : stanza.lines)
                            {
                                if (kobo) kobo->next_para();
                                out.append("<p class=\"verse\">");
                                render_inlines(file_name, verse, out, kobo);
                                out.append("</p>\n");
                            }
                            out.append("</div>\n");
                        }
                        render_blocks(file_name, b.poem_tail, out, kobo);
                        out.append("</div>\n");
                        break;
                    case block_kind::table:
                        if (!b.rows.empty())
                        {
                            out.append("<table" + id_attr + ">\n");
                            for (const auto& row : b.rows)
                            {
                                out.append("  <tr>");
                                for (const auto& cell : row.cells)
                                {
                                    if (kobo) kobo->next_para();
                                    const std::string_view tag = cell.is_header ? "th" : "td";
                                    out.append("<");
                                    out.append(tag);
                                    out.append(id_attr_for(file_name, cell.id));
                                    if (cell.colspan > 1)
                                    {
                                        out.append(std::format(" colspan=\"{}\"", cell.colspan));
                                    }
                                    if (cell.rowspan > 1)
                                    {
                                        out.append(std::format(" rowspan=\"{}\"", cell.rowspan));
                                    }
                                    out.append(">");
                                    render_inlines(file_name, cell.inlines, out, kobo);
                                    out.append("</");
                                    out.append(tag);
                                    out.append(">");
                                }
                                out.append("</tr>\n");
                            }
                            out.append("</table>\n");
                        }
                        break;
                    }
                }
            }

            void render_heading_blocks(const std::string&               file_name,
                                       const std::span<const fb2_block> title_blocks,
                                       const int                        level,
                                       const std::string&               anchor_id,
                                       std::string&                     out,
                                       kobo_state*                      kobo = nullptr)
            {
                const int         clamped = std::clamp(level, 1, 6);
                const std::string tag     = std::format("h{}", clamped);
                const bool        emit_anchor = !anchor_id.empty() && try_mark_emitted(file_name, anchor_id);

                if (title_blocks.empty())
                {
                    if (emit_anchor)
                    {
                        out.append("<div id=\"" + anchor_id + "\">&#160;</div>\n");
                    }
                    return;
                }

                bool first = true;
                for (const auto& tb : title_blocks)
                {
                    if (tb.kind != block_kind::paragraph)
                    {
                        continue;
                    }
                    if (kobo) kobo->next_para();
                    out.append("<");
                    out.append(tag);
                    std::string extra_inner_id;
                    if (first && emit_anchor)
                    {
                        out.append(" id=\"");
                        out.append(anchor_id);
                        out.append("\"");
                        first = false;
                        // Preserve distinct tb.id as an inner span if the first title paragraph also had its own id.
                        if (!tb.id.empty())
                        {
                            extra_inner_id = id_attr_for(file_name, tb.id);
                        }
                    }
                    else
                    {
                        if (first) first = false;
                        out.append(id_attr_for(file_name, tb.id));
                    }
                    out.append(">");
                    if (!extra_inner_id.empty())
                    {
                        out.append("<span" + extra_inner_id + "></span>");
                    }
                    render_inlines(file_name, tb.inlines, out, kobo);
                    out.append("</");
                    out.append(tag);
                    out.append(">\n");
                }

                if (first && emit_anchor)
                {
                    out.append("<div id=\"" + anchor_id + "\">&#160;</div>\n");
                }
            }

            void render_inline_subsection(const std::string& file_name,
                                          const fb2_section& sec,
                                          const int          level,
                                          std::string&       out,
                                          kobo_state*        kobo = nullptr)
            {
                std::string anchor_id;
                if (const auto it = subsection_anchor_ids.find(&sec); it != subsection_anchor_ids.end())
                {
                    anchor_id = it->second;
                }
                else if (!sec.id.empty() && global_ids.contains(sec.id) && global_ids.at(sec.id).file_name == file_name)
                {
                    anchor_id = global_ids.at(sec.id).xml_id;
                }

                render_heading_blocks(file_name, sec.title_blocks, level, anchor_id, out, kobo);
                render_blocks(file_name, sec.blocks, out, kobo);
                for (const auto& sub : sec.subsections)
                {
                    render_inline_subsection(file_name, sub, level + 1, out, kobo);
                }
            }

            std::string render_chapter_xhtml(const chapter_unit& ch)
            {
                std::string out = xhtml_header(ch.page_title, true);
                kobo_state  kobo_storage;
                kobo_state* kobo = is_kepub ? &kobo_storage : nullptr;

                std::string sec_anchor;
                if (!ch.section_id.empty() && global_ids.contains(ch.section_id)
                    && global_ids.at(ch.section_id).file_name == ch.file_name)
                {
                    sec_anchor = global_ids.at(ch.section_id).xml_id;
                }

                std::string body_content;
                render_heading_blocks(ch.file_name, ch.title_blocks, ch.base_heading_level, sec_anchor, body_content, kobo);
                render_blocks(ch.file_name, ch.blocks, body_content, kobo);
                for (const auto* sub : ch.inline_subsections)
                {
                    render_inline_subsection(ch.file_name, *sub, ch.base_heading_level + 1, body_content, kobo);
                }

                // XHTML 1.1 requires at least one block element inside <body>.
                if (body_content.empty())
                {
                    body_content = "<p>&#160;</p>\n";
                }
                out.append(body_content);

                append_xhtml_footer(out, true);
                return out;
            }

            std::string render_cover_xhtml() const
            {
                std::string out = xhtml_header("Cover", true);
                out.append("<div class=\"cover-wrap\">");
                if (is_kepub)
                {
                    out.append("<span class=\"koboSpan\" id=\"kobo.1.1\">");
                }
                out.append("<img src=\"../images/");
                out.append(xml_escape(cover_binary->filename));
                out.append("\" alt=\"Cover\"/>");
                if (is_kepub)
                {
                    out.append("</span>");
                }
                out.append("</div>\n");
                append_xhtml_footer(out, true);
                return out;
            }

            std::string render_title_xhtml()
            {
                std::string out = xhtml_header(book_title, true);
                kobo_state  kobo_storage;
                kobo_state* kobo = is_kepub ? &kobo_storage : nullptr;

                auto emit_wrapped_text = [&](const std::string_view text)
                {
                    if (kobo)
                    {
                        kobo->next_para();
                        out.append("<span class=\"koboSpan\" id=\"");
                        out.append(kobo->next_span_id());
                        out.append("\">");
                        out.append(xml_escape(text));
                        out.append("</span>");
                    }
                    else
                    {
                        out.append(xml_escape(text));
                    }
                };

                out.append("<div class=\"title-page\">\n");
                out.append("  <h1>");
                emit_wrapped_text(book_title);
                out.append("</h1>\n");
                if (!doc.meta.authors.empty())
                {
                    out.append("  <p class=\"authors\">");
                    emit_wrapped_text(join_strings(doc.meta.authors, ", "));
                    out.append("</p>\n");
                }
                if (!doc.meta.series.empty())
                {
                    std::string series_str = doc.meta.series;
                    if (!doc.meta.series_index.empty())
                    {
                        series_str += " #" + doc.meta.series_index;
                    }
                    out.append("  <p class=\"series\">");
                    emit_wrapped_text(series_str);
                    out.append("</p>\n");
                }
                if (!doc.meta.annotation.empty())
                {
                    out.append("  <div class=\"annotation\">\n");
                    render_blocks("title.xhtml", doc.meta.annotation, out, kobo);
                    out.append("  </div>\n");
                }
                out.append("</div>\n");
                append_xhtml_footer(out, true);
                return out;
            }

            std::string render_notes_xhtml()
            {
                std::string out = xhtml_header("Notes", true);
                kobo_state  kobo_storage;
                kobo_state* kobo = is_kepub ? &kobo_storage : nullptr;

                if (kobo)
                {
                    kobo->next_para();
                    out.append("<h1><span class=\"koboSpan\" id=\"" + kobo->next_span_id() + "\">Notes</span></h1>\n");
                }
                else
                {
                    out.append("<h1>Notes</h1>\n");
                }

                for (size_t i = 0; i < doc.notes.size(); ++i)
                {
                    const auto&       note   = doc.notes[i];
                    const std::string xml_id = note_xml_ids[i];
                    // Mark note container id emitted before rendering inner blocks so a matching <p id="..."> cannot duplicate it.
                    try_mark_emitted("notes.xhtml", xml_id);

                    if (is_epub3)
                    {
                        out.append("<aside id=\"");
                        out.append(xml_id);
                        out.append("\" class=\"note\" epub:type=\"footnote\">\n");
                    }
                    else
                    {
                        out.append("<div id=\"");
                        out.append(xml_id);
                        out.append("\" class=\"note\">\n");
                    }

                    if (!note.title.empty())
                    {
                        out.append("  <p class=\"note-title\">");
                        if (kobo)
                        {
                            kobo->next_para();
                            out.append("<span class=\"koboSpan\" id=\"" + kobo->next_span_id() + "\">");
                            out.append(xml_escape(note.title));
                            out.append("</span>");
                        }
                        else
                        {
                            out.append(xml_escape(note.title));
                        }
                        out.append("</p>\n");
                    }

                    render_blocks("notes.xhtml", note.blocks, out, kobo);

                    // Emit back-reference link(s) to every unique reference site.
                    if (!note_backlinks[i].empty())
                    {
                        out.append("  <p class=\"no-indent\">");
                        for (size_t b = 0; b < note_backlinks[i].size(); ++b)
                        {
                            if (b > 0) out.append(" ");
                            out.append("<a href=\"");
                            out.append(xml_escape(note_backlinks[i][b].file_name));
                            out.append("#");
                            out.append(note_backlinks[i][b].ref_id);
                            out.append("\">&#8617;</a>");
                        }
                        out.append("</p>\n");
                    }

                    out.append(is_epub3 ? "</aside>\n" : "</div>\n");
                }

                append_xhtml_footer(out, true);
                return out;
            }

            void emit_html_toc_list(const std::span<const toc_entry> items, std::string& out) const
            {
                if (items.empty())
                {
                    return;
                }
                out.append("<ol class=\"toc-list\">\n");
                for (const auto& item : items)
                {
                    std::string href = item.href;
                    if (href.starts_with("text/"))
                    {
                        href.erase(0, 5);
                    }
                    out.append("  <li><a href=\"");
                    out.append(xml_escape(href));
                    out.append("\">");
                    out.append(xml_escape(item.title));
                    out.append("</a>");
                    if (!item.children.empty())
                    {
                        out.push_back('\n');
                        emit_html_toc_list(item.children, out);
                    }
                    out.append("</li>\n");
                }
                out.append("</ol>\n");
            }

            std::string render_nav_xhtml() const
            {
                // Never wrap nav.xhtml in KEPUB book-columns/book-inner or koboSpan.
                std::string out = xhtml_header("Table of Contents", false);
                out.append("<nav epub:type=\"toc\" id=\"toc\">\n");
                out.append("  <h1>Table of Contents</h1>\n");
                if (toc_roots.empty())
                {
                    out.append("  <ol class=\"toc-list\"><li><a href=\"");
                    out.append(chapters.front().file_name);
                    out.append("\">");
                    out.append(xml_escape(book_title));
                    out.append("</a></li></ol>\n");
                }
                else
                {
                    emit_html_toc_list(toc_roots, out);
                }
                out.append("</nav>\n");
                append_xhtml_footer(out, false);
                return out;
            }

            std::string render_epub2_toc_xhtml() const
            {
                // Never wrap toc.xhtml in KEPUB book-columns/book-inner or koboSpan.
                std::string out = xhtml_header("Table of Contents", false);
                out.append("<h1>Table of Contents</h1>\n");
                if (toc_roots.empty())
                {
                    out.append("<ol class=\"toc-list\"><li><a href=\"");
                    out.append(chapters.front().file_name);
                    out.append("\">");
                    out.append(xml_escape(book_title));
                    out.append("</a></li></ol>\n");
                }
                else
                {
                    emit_html_toc_list(toc_roots, out);
                }
                append_xhtml_footer(out, false);
                return out;
            }

            int emit_ncx_points(const std::span<const toc_entry> items, std::string& out, int& play_order, const int depth) const
            {
                int max_depth = depth;
                for (const auto& item : items)
                {
                    const int order = ++play_order;
                    out.append(std::format("    <navPoint id=\"navPoint-{}\" playOrder=\"{}\">\n", order, order));
                    out.append("      <navLabel><text>");
                    out.append(xml_escape(item.title));
                    out.append("</text></navLabel>\n");
                    out.append("      <content src=\"");
                    out.append(xml_escape(item.href));
                    out.append("\"/>\n");
                    if (!item.children.empty())
                    {
                        max_depth = std::max(max_depth, emit_ncx_points(item.children, out, play_order, depth + 1));
                    }
                    out.append("    </navPoint>\n");
                }
                return max_depth;
            }

            std::string render_toc_ncx() const
            {
                std::string nav_map;
                int         play_order = 0;
                int         max_depth  = 1;

                if (toc_roots.empty())
                {
                    const toc_entry single{.title = book_title, .href = "text/" + chapters.front().file_name};
                    std::array<toc_entry, 1> list{single};
                    max_depth = emit_ncx_points(list, nav_map, play_order, 1);
                }
                else
                {
                    max_depth = emit_ncx_points(toc_roots, nav_map, play_order, 1);
                }

                std::string out;
                out.append("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
                if (!is_epub3)
                {
                    out.append("<!DOCTYPE ncx PUBLIC \"-//NISO//DTD ncx 2005-1//EN\" "
                               "\"http://www.daisy.org/z3986/2005/ncx-2005-1.dtd\">\n");
                }
                out.append("<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">\n");
                out.append("  <head>\n");
                out.append("    <meta name=\"dtb:uid\" content=\"" + xml_escape(book_uid) + "\"/>\n");
                out.append(std::format("    <meta name=\"dtb:depth\" content=\"{}\"/>\n", max_depth));
                out.append("    <meta name=\"dtb:totalPageCount\" content=\"0\"/>\n");
                out.append("    <meta name=\"dtb:maxPageNumber\" content=\"0\"/>\n");
                out.append("  </head>\n");
                out.append("  <docTitle><text>" + xml_escape(book_title) + "</text></docTitle>\n");
                out.append("  <navMap>\n");
                out.append(nav_map);
                out.append("  </navMap>\n");
                out.append("</ncx>\n");
                return out;
            }

            std::string render_content_opf(const std::vector<const fb2_binary*>& included_images) const
            {
                std::string out;
                out.append("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
                out.append(is_epub3
                               ? "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"BookId\">\n"
                               : "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\" unique-identifier=\"BookId\">\n");

                // Metadata.
                out.append("  <metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"");
                if (!is_epub3)
                {
                    out.append(" xmlns:opf=\"http://www.idpf.org/2007/opf\"");
                }
                out.append(">\n");
                out.append("    <dc:identifier id=\"BookId\">" + xml_escape(book_uid) + "</dc:identifier>\n");
                out.append("    <dc:title>" + xml_escape(book_title) + "</dc:title>\n");
                out.append("    <dc:language>" + xml_escape(lang) + "</dc:language>\n");

                for (const auto& author : doc.meta.authors)
                {
                    out.append("    <dc:creator>" + xml_escape(author) + "</dc:creator>\n");
                }
                for (const auto& genre : doc.meta.genres)
                {
                    out.append("    <dc:subject>" + xml_escape(genre) + "</dc:subject>\n");
                }
                if (const auto opf_date = normalize_opf_date(doc.meta.date); !opf_date.empty())
                {
                    out.append("    <dc:date>" + xml_escape(opf_date) + "</dc:date>\n");
                }
                if (is_epub3)
                {
                    out.append("    <meta property=\"dcterms:modified\">" + utc_timestamp_iso8601() + "</meta>\n");
                }

                // Cover metadata: include <meta name="cover"/> for both EPUB 2 and EPUB 3 (Kindle Send to Kindle expects it).
                if (cover_binary)
                {
                    out.append("    <meta name=\"cover\" content=\"cover-img\"/>\n");
                }

                // Series metadata.
                if (!doc.meta.series.empty())
                {
                    if (is_epub3)
                    {
                        out.append("    <meta property=\"belongs-to-collection\" id=\"series-id\">" + xml_escape(doc.meta.series)
                                   + "</meta>\n");
                        out.append("    <meta refines=\"#series-id\" property=\"collection-type\">series</meta>\n");
                        if (!doc.meta.series_index.empty())
                        {
                            out.append("    <meta refines=\"#series-id\" property=\"group-position\">"
                                       + xml_escape(doc.meta.series_index) + "</meta>\n");
                        }
                    }
                    out.append("    <meta name=\"calibre:series\" content=\"" + xml_escape(doc.meta.series) + "\"/>\n");
                    if (!doc.meta.series_index.empty())
                    {
                        out.append("    <meta name=\"calibre:series_index\" content=\"" + xml_escape(doc.meta.series_index) + "\"/>\n");
                    }
                }
                out.append("  </metadata>\n");

                // Manifest.
                out.append("  <manifest>\n");
                out.append("    <item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/>\n");
                out.append("    <item id=\"css\" href=\"styles/main.css\" media-type=\"text/css\"/>\n");
                if (is_epub3)
                {
                    out.append("    <item id=\"nav\" href=\"text/nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>\n");
                }
                else
                {
                    out.append("    <item id=\"toc\" href=\"text/toc.xhtml\" media-type=\"application/xhtml+xml\"/>\n");
                }
                if (cover_binary)
                {
                    out.append("    <item id=\"cover-page\" href=\"text/cover.xhtml\" media-type=\"application/xhtml+xml\"/>\n");
                }
                out.append("    <item id=\"title-page\" href=\"text/title.xhtml\" media-type=\"application/xhtml+xml\"/>\n");
                for (const auto& ch : chapters)
                {
                    out.append("    <item id=\"" + ch.manifest_id + "\" href=\"text/" + ch.file_name
                               + "\" media-type=\"application/xhtml+xml\"/>\n");
                }
                if (!doc.notes.empty())
                {
                    out.append("    <item id=\"notes\" href=\"text/notes.xhtml\" media-type=\"application/xhtml+xml\"/>\n");
                }
                for (size_t i = 0; i < included_images.size(); ++i)
                {
                    const auto*       img      = included_images[i];
                    const bool        is_cover = (img == cover_binary);
                    const std::string item_id  = is_cover ? "cover-img" : std::format("img{:03}", i + 1);
                    out.append("    <item id=\"" + item_id + "\" href=\"images/" + xml_escape(img->filename)
                               + "\" media-type=\"" + xml_escape(img->media_type) + "\"");
                    // In EPUB 3 (and KEPUB 2 as intentional Kobo thumbnail extension), mark cover-image.
                    if (is_cover && (is_epub3 || is_kepub))
                    {
                        out.append(" properties=\"cover-image\"");
                    }
                    out.append("/>\n");
                }
                out.append("  </manifest>\n");

                // Spine.
                out.append("  <spine toc=\"ncx\">\n");
                if (cover_binary)
                {
                    out.append("    <itemref idref=\"cover-page\"/>\n");
                }
                out.append("    <itemref idref=\"title-page\"/>\n");
                if (!is_epub3)
                {
                    out.append("    <itemref idref=\"toc\"/>\n");
                }
                for (const auto& ch : chapters)
                {
                    out.append("    <itemref idref=\"" + ch.manifest_id + "\"/>\n");
                }
                if (!doc.notes.empty())
                {
                    out.append("    <itemref idref=\"notes\"/>\n");
                }
                out.append("  </spine>\n");

                // Guide (EPUB 2 only; deprecated in EPUB 3 where <nav epub:type="toc"> is standard,
                // and in EPUB 2 all guide targets are in the spine).
                if (!is_epub3)
                {
                    out.append("  <guide>\n");
                    if (cover_binary)
                    {
                        out.append("    <reference type=\"cover\" title=\"Cover\" href=\"text/cover.xhtml\"/>\n");
                    }
                    out.append("    <reference type=\"toc\" title=\"Table of Contents\" href=\"text/toc.xhtml\"/>\n");
                    out.append("    <reference type=\"text\" title=\"Start\" href=\"text/" + chapters.front().file_name + "\"/>\n");
                    out.append("  </guide>\n");
                }

                out.append("</package>\n");
                return out;
            }

            std::expected<std::vector<std::byte>, std::string> build()
            {
                is_epub3   = (variant == epub_variant::epub3 || variant == epub_variant::kepub3);
                is_kepub   = (variant == epub_variant::kepub2 || variant == epub_variant::kepub3);
                lang       = normalize_bcp47_lang(doc.meta.lang);
                book_uid   = sanitize_single_line_meta(doc.meta.id);
                if (book_uid.empty())
                {
                    book_uid = "urn:litrealm:book:untitled";
                }
                book_title = sanitize_single_line_meta(doc.meta.title);
                if (book_title.empty())
                {
                    book_title = "Untitled";
                }

                // Resolve cover binary (must be a supported image MIME for this EPUB version).
                for (const auto& cov_id : doc.meta.cover_ids)
                {
                    if (const auto* bin = doc.find_binary(cov_id); bin && is_supported_image_mime(bin->media_type, is_epub3))
                    {
                        cover_binary = bin;
                        break;
                    }
                }

                std::vector<const fb2_binary*> included_images;
                for (const auto& bin : doc.binaries)
                {
                    if (is_supported_image_mime(bin.media_type, is_epub3))
                    {
                        included_images.push_back(&bin);
                    }
                }

                plan_chapters_and_ids();

                zip_writer zw;
                if (const auto started = zw.begin(); !started)
                {
                    return std::unexpected{started.error()};
                }

                // OCF mandatory entry 0: uncompressed "mimetype" with no extra field and no Data Descriptor.
                if (const auto r = zw.add_stored("mimetype", "application/epub+zip", true); !r)
                {
                    return std::unexpected{r.error()};
                }

                constexpr std::string_view container_xml =
                    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                    "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">\n"
                    "  <rootfiles>\n"
                    "    <rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/>\n"
                    "  </rootfiles>\n"
                    "</container>\n";

                if (const auto r = zw.add_deflated("META-INF/container.xml", container_xml, true); !r)
                {
                    return std::unexpected{r.error()};
                }
                if (const auto r = zw.add_deflated("OEBPS/styles/main.css", main_css, true); !r)
                {
                    return std::unexpected{r.error()};
                }

                // Render chapters first so note backlinks are completely populated before notes.xhtml.
                if (cover_binary)
                {
                    if (const auto r = zw.add_deflated("OEBPS/text/cover.xhtml", render_cover_xhtml(), true); !r)
                    {
                        return std::unexpected{r.error()};
                    }
                }
                if (const auto r = zw.add_deflated("OEBPS/text/title.xhtml", render_title_xhtml(), true); !r)
                {
                    return std::unexpected{r.error()};
                }

                for (const auto& ch : chapters)
                {
                    if (const auto r = zw.add_deflated("OEBPS/text/" + ch.file_name, render_chapter_xhtml(ch), true); !r)
                    {
                        return std::unexpected{r.error()};
                    }
                }

                if (!doc.notes.empty())
                {
                    if (const auto r = zw.add_deflated("OEBPS/text/notes.xhtml", render_notes_xhtml(), true); !r)
                    {
                        return std::unexpected{r.error()};
                    }
                }

                if (is_epub3)
                {
                    if (const auto r = zw.add_deflated("OEBPS/text/nav.xhtml", render_nav_xhtml(), true); !r)
                    {
                        return std::unexpected{r.error()};
                    }
                }
                else
                {
                    if (const auto r = zw.add_deflated("OEBPS/text/toc.xhtml", render_epub2_toc_xhtml(), true); !r)
                    {
                        return std::unexpected{r.error()};
                    }
                }

                if (const auto r = zw.add_deflated("OEBPS/toc.ncx", render_toc_ncx(), true); !r)
                {
                    return std::unexpected{r.error()};
                }
                if (const auto r = zw.add_deflated("OEBPS/content.opf", render_content_opf(included_images), true); !r)
                {
                    return std::unexpected{r.error()};
                }

                for (const auto* img : included_images)
                {
                    if (const auto r = zw.add_deflated("OEBPS/images/" + img->filename, img->data, true); !r)
                    {
                        return std::unexpected{r.error()};
                    }
                }

                return zw.finish();
            }
        };
    }

    std::expected<std::vector<std::byte>, std::string> build_epub(const fb2_document& doc, const epub_variant variant)
    {
        epub_builder builder{doc, variant};
        return builder.build();
    }
}
