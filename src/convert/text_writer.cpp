#include "convert/text_writer.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace litrealm::convert
{
    namespace
    {
        bool is_external_href(const std::string_view href) noexcept
        {
            return href.starts_with("http://") || href.starts_with("https://") || href.starts_with("mailto:");
        }

        std::string strip_hash(std::string_view href)
        {
            if (!href.empty() && href.front() == '#')
            {
                href.remove_prefix(1);
            }
            return std::string{href};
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

        std::string collapse_single_line(const std::string_view text)
        {
            std::string out;
            out.reserve(text.size());
            bool prev_space = false;
            for (const char c : text)
            {
                if (c == '\r' || c == '\n' || c == '\t' || c == ' ')
                {
                    if (!prev_space && !out.empty())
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
            while (!out.empty() && out.back() == ' ')
            {
                out.pop_back();
            }
            return out;
        }

        // ==================== Plain Text (TXT) ====================

        std::string render_txt_inlines(const std::span<const fb2_inline> inlines)
        {
            std::string out;
            for (const auto& run : inlines)
            {
                switch (run.kind)
                {
                case inline_kind::text:
                    out.append(run.text);
                    break;
                case inline_kind::image:
                    if (!run.alt.empty())
                    {
                        out.append("[");
                        out.append(run.alt);
                        out.append("]");
                    }
                    break;
                case inline_kind::link:
                {
                    const std::string label = render_txt_inlines(run.children);
                    out.append(label);
                    if (is_external_href(run.href) && label != run.href)
                    {
                        out.append(" (");
                        out.append(run.href);
                        out.append(")");
                    }
                    break;
                }
                default:
                    out.append(render_txt_inlines(run.children));
                    break;
                }
            }
            return out;
        }

        void append_indented_lines(std::string& out, const std::string_view text, const std::string_view prefix)
        {
            size_t pos = 0;
            while (pos < text.size())
            {
                const auto nl   = text.find('\n', pos);
                const auto end  = nl == std::string_view::npos ? text.size() : nl;
                const auto line = text.substr(pos, end - pos);
                if (!line.empty())
                {
                    out.append(prefix);
                    out.append(line);
                }
                out.push_back('\n');
                if (nl == std::string_view::npos) break;
                pos = nl + 1;
            }
        }

        void render_txt_blocks(const std::span<const fb2_block> blocks,
                               std::string&                     out,
                               const std::string_view           indent = "")
        {
            for (const auto& b : blocks)
            {
                switch (b.kind)
                {
                case block_kind::empty_line:
                    out.push_back('\n');
                    break;
                case block_kind::paragraph:
                case block_kind::subtitle:
                case block_kind::text_author:
                case block_kind::date:
                {
                    const auto line = render_txt_inlines(b.inlines);
                    if (!line.empty())
                    {
                        out.append(indent);
                        if (b.kind == block_kind::text_author || b.kind == block_kind::date)
                        {
                            out.append("— ");
                        }
                        out.append(line);
                        out.append("\n\n");
                    }
                    break;
                }
                case block_kind::image:
                    if (!b.alt.empty())
                    {
                        out.append(indent);
                        out.append("[");
                        out.append(b.alt);
                        out.append("]\n\n");
                    }
                    break;
                case block_kind::epigraph:
                case block_kind::cite:
                {
                    std::string sub;
                    render_txt_blocks(b.children, sub);
                    if (!sub.empty())
                    {
                        append_indented_lines(out, sub, std::string{indent} + "    ");
                    }
                    break;
                }
                case block_kind::poem:
                {
                    const std::string poem_indent = std::string{indent} + "    ";
                    render_txt_blocks(b.poem_title, out, poem_indent);
                    render_txt_blocks(b.poem_epigraphs, out, poem_indent);
                    for (const auto& stanza : b.stanzas)
                    {
                        render_txt_blocks(stanza.title, out, poem_indent);
                        render_txt_blocks(stanza.subtitles, out, poem_indent);
                        for (const auto& verse : stanza.lines)
                        {
                            out.append(poem_indent);
                            out.append(render_txt_inlines(verse));
                            out.push_back('\n');
                        }
                        out.push_back('\n');
                    }
                    render_txt_blocks(b.poem_tail, out, poem_indent);
                    break;
                }
                case block_kind::table:
                {
                    for (const auto& row : b.rows)
                    {
                        out.append(indent);
                        for (size_t c = 0; c < row.cells.size(); ++c)
                        {
                            if (c > 0) out.append(" | ");
                            out.append(collapse_single_line(render_txt_inlines(row.cells[c].inlines)));
                        }
                        out.push_back('\n');
                    }
                    if (!b.rows.empty()) out.push_back('\n');
                    break;
                }
                }
            }
        }

        void render_txt_section(const fb2_section& sec, std::string& out)
        {
            if (!sec.title_lines.empty())
            {
                for (const auto& line : sec.title_lines)
                {
                    out.append(line);
                    out.push_back('\n');
                }
                out.append("---\n\n");
            }
            render_txt_blocks(sec.blocks, out);
            for (const auto& sub : sec.subsections)
            {
                render_txt_section(sub, out);
            }
        }

        // ==================== Markdown ====================

        std::string yaml_quote(const std::string_view text)
        {
            std::string out;
            out.reserve(text.size() + 2);
            out.push_back('"');
            for (const unsigned char c : text)
            {
                switch (c)
                {
                case '\\': out.append("\\\\"); break;
                case '"':  out.append("\\\""); break;
                case '\n': out.append("\\n"); break;
                case '\r': out.append("\\r"); break;
                case '\t': out.append("\\t"); break;
                default:
                    if (c < 0x20 || c == 0x7F)
                    {
                        out.append(std::format("\\u{:04X}", static_cast<unsigned>(c)));
                    }
                    else
                    {
                        out.push_back(static_cast<char>(c));
                    }
                    break;
                }
            }
            out.push_back('"');
            return out;
        }

        std::string escape_md_text(const std::string_view text)
        {
            std::string out;
            out.reserve(text.size() + 8);
            for (const char c : text)
            {
                if (c == '\\' || c == '*' || c == '_' || c == '`' || c == '~' || c == '[' || c == ']' || c == '<' || c == '>')
                {
                    out.push_back('\\');
                }
                out.push_back(c);
            }
            return out;
        }

        std::string escape_md_paragraph_start(std::string line)
        {
            if (line.empty())
            {
                return line;
            }
            // Prevent block-leading Markdown syntax (# heading, -/+ list, ---/=== rules/setext, 1. ordered list).
            if (line.front() == '#' || line.front() == '-' || line.front() == '+' || line.front() == '=')
            {
                line.insert(line.begin(), '\\');
            }
            else if (line.front() >= '0' && line.front() <= '9')
            {
                size_t i = 0;
                while (i < line.size() && line[i] >= '0' && line[i] <= '9') ++i;
                if (i < line.size() && (line[i] == '.' || line[i] == ')') && i + 1 < line.size() && line[i + 1] == ' ')
                {
                    line.insert(line.begin() + static_cast<ptrdiff_t>(i), '\\');
                }
            }
            return line;
        }

        bool is_pure_footnote_marker(const std::string_view text)
        {
            size_t b = 0;
            size_t e = text.size();
            while (b < e && (text[b] == ' ' || text[b] == '\t')) ++b;
            while (e > b && (text[e - 1] == ' ' || text[e - 1] == '\t')) --e;
            const auto sv = text.substr(b, e - b);
            if (sv.empty() || sv.size() > 12)
            {
                return false;
            }
            bool has_punct = false;
            for (const unsigned char c : sv)
            {
                if (c >= '0' && c <= '9')
                {
                    continue;
                }
                if (c == '[' || c == ']' || c == '(' || c == ')' || c == '*' || c == '^' || c == '#')
                {
                    has_punct = true;
                    continue;
                }
                return false;
            }
            // Keep bare 4+ digit numbers (e.g. years like "1984") as visible anchor text.
            return has_punct || sv.size() <= 3;
        }

        std::string format_md_link_destination(const std::string_view href)
        {
            bool needs_angles = false;
            for (const unsigned char c : href)
            {
                if (c <= 0x20 || c == '(' || c == ')' || c == '<' || c == '>' || c == '\\')
                {
                    needs_angles = true;
                    break;
                }
            }
            if (!needs_angles)
            {
                return std::string{href};
            }
            std::string out;
            out.reserve(href.size() + 4);
            out.push_back('<');
            for (const char c : href)
            {
                if (c == '<' || c == '>' || c == '\\')
                {
                    out.push_back('\\');
                }
                else if (c == '\r' || c == '\n')
                {
                    continue;
                }
                out.push_back(c);
            }
            out.push_back('>');
            return out;
        }

        std::string escape_md_table_cell(const std::string_view text)
        {
            std::string line = collapse_single_line(text);
            std::string out;
            out.reserve(line.size());
            for (const char c : line)
            {
                if (c == '|')
                {
                    out.append("\\|");
                }
                else
                {
                    out.push_back(c);
                }
            }
            return out;
        }

        std::string sanitize_md_footnote_id(const std::string_view raw, const size_t fallback_index)
        {
            std::string out;
            out.reserve(raw.size() + 4);
            for (const unsigned char c : raw)
            {
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')
                {
                    out.push_back(static_cast<char>(c));
                }
                else
                {
                    out.push_back('_');
                }
            }
            if (out.empty())
            {
                out = std::format("fn_{}", fallback_index);
            }
            return out;
        }

        struct md_context
        {
            const fb2_document&                          doc;
            std::vector<std::string>                     note_ids;
            std::unordered_map<std::string, std::string> note_id_map;

            void build_note_ids()
            {
                std::unordered_set<std::string> used_md_ids;
                note_ids.resize(doc.notes.size());
                for (size_t i = 0; i < doc.notes.size(); ++i)
                {
                    if (note_id_map.contains(doc.notes[i].id))
                    {
                        continue;
                    }
                    std::string base = sanitize_md_footnote_id(doc.notes[i].id, i + 1);
                    std::string id   = base;
                    size_t      n    = 2;
                    while (used_md_ids.contains(id))
                    {
                        id = std::format("{}_{}", base, n++);
                    }
                    used_md_ids.insert(id);
                    note_ids[i] = id;
                    note_id_map.emplace(doc.notes[i].id, std::move(id));
                }
            }
        };

        std::string render_md_code(const std::string_view raw_code)
        {
            if (raw_code.empty())
            {
                return {};
            }

            // Replace newlines with spaces so blank lines inside <code> cannot split a Markdown paragraph.
            std::string code;
            code.reserve(raw_code.size());
            for (const char c : raw_code)
            {
                code.push_back((c == '\r' || c == '\n') ? ' ' : c);
            }

            // Choose a backtick fence longer than any backtick run in `code`.
            size_t max_run = 0;
            size_t cur_run = 0;
            bool   has_non_space = false;
            for (const char c : code)
            {
                if (c != ' ') has_non_space = true;
                if (c == '`')
                {
                    max_run = std::max(max_run, ++cur_run);
                }
                else
                {
                    cur_run = 0;
                }
            }
            const std::string fence(max_run + 1, '`');
            const bool pad = code.front() == '`' || code.back() == '`'
                             || (has_non_space && code.front() == ' ' && code.back() == ' ');
            if (pad)
            {
                return fence + " " + code + " " + fence;
            }
            return fence + code + fence;
        }

        std::string render_md_inlines(const std::span<const fb2_inline> inlines, const md_context& ctx)
        {
            std::string out;
            for (const auto& run : inlines)
            {
                switch (run.kind)
                {
                case inline_kind::text:
                    out.append(escape_md_text(run.text));
                    break;
                case inline_kind::strong:
                {
                    const auto inner = render_md_inlines(run.children, ctx);
                    if (!inner.empty())
                    {
                        out.append("**");
                        out.append(inner);
                        out.append("**");
                    }
                    break;
                }
                case inline_kind::emphasis:
                {
                    const auto inner = render_md_inlines(run.children, ctx);
                    if (!inner.empty())
                    {
                        out.append("*");
                        out.append(inner);
                        out.append("*");
                    }
                    break;
                }
                case inline_kind::strikethrough:
                {
                    const auto inner = render_md_inlines(run.children, ctx);
                    if (!inner.empty())
                    {
                        out.append("~~");
                        out.append(inner);
                        out.append("~~");
                    }
                    break;
                }
                case inline_kind::sub:
                {
                    const auto inner = render_md_inlines(run.children, ctx);
                    if (!inner.empty())
                    {
                        out.append("<sub>");
                        out.append(inner);
                        out.append("</sub>");
                    }
                    break;
                }
                case inline_kind::sup:
                {
                    const auto inner = render_md_inlines(run.children, ctx);
                    if (!inner.empty())
                    {
                        out.append("<sup>");
                        out.append(inner);
                        out.append("</sup>");
                    }
                    break;
                }
                case inline_kind::code:
                    out.append(render_md_code(plain_text_of(run.children)));
                    break;
                case inline_kind::style:
                    out.append(render_md_inlines(run.children, ctx));
                    break;
                case inline_kind::image:
                    // Single-file Markdown cannot embed local images; emit escaped alt text if any, never dangling ![](...).
                    if (!run.alt.empty())
                    {
                        out.append("\\[");
                        out.append(escape_md_text(run.alt));
                        out.append("\\]");
                    }
                    break;
                case inline_kind::link:
                {
                    const std::string target_id = strip_hash(run.href);
                    if (const auto it = ctx.note_id_map.find(target_id); it != ctx.note_id_map.end())
                    {
                        const std::string plain = plain_text_of(run.children);
                        if (!plain.empty() && !is_pure_footnote_marker(plain))
                        {
                            out.append(render_md_inlines(run.children, ctx));
                        }
                        out.append("[^");
                        out.append(it->second);
                        out.append("]");
                    }
                    else if (is_external_href(run.href))
                    {
                        const auto label = render_md_inlines(run.children, ctx);
                        out.append("[");
                        out.append(label.empty() ? escape_md_text(run.href) : label);
                        out.append("](");
                        out.append(format_md_link_destination(run.href));
                        out.append(")");
                    }
                    else
                    {
                        out.append(render_md_inlines(run.children, ctx));
                    }
                    break;
                }
                }
            }
            return out;
        }

        void render_md_blocks(const std::span<const fb2_block> blocks, const md_context& ctx, std::string& out)
        {
            for (const auto& b : blocks)
            {
                switch (b.kind)
                {
                case block_kind::empty_line:
                    out.append("---\n\n");
                    break;
                case block_kind::paragraph:
                {
                    const auto line = escape_md_paragraph_start(render_md_inlines(b.inlines, ctx));
                    if (!line.empty())
                    {
                        out.append(line);
                        out.append("\n\n");
                    }
                    break;
                }
                case block_kind::subtitle:
                {
                    const auto line = render_md_inlines(b.inlines, ctx);
                    if (!line.empty())
                    {
                        out.append("### ");
                        out.append(line);
                        out.append("\n\n");
                    }
                    break;
                }
                case block_kind::text_author:
                case block_kind::date:
                {
                    // Render plain escaped text inside `*— ...*` so inner <emphasis> never breaks Markdown italics.
                    const auto line = escape_md_text(plain_text_of(b.inlines));
                    if (!line.empty())
                    {
                        out.append("*— ");
                        out.append(line);
                        out.append("*\n\n");
                    }
                    break;
                }
                case block_kind::image:
                    if (!b.alt.empty())
                    {
                        out.append("*\\[");
                        out.append(escape_md_text(b.alt));
                        out.append("\\]*\n\n");
                    }
                    break;
                case block_kind::epigraph:
                case block_kind::cite:
                {
                    std::string sub;
                    render_md_blocks(b.children, ctx, sub);
                    while (!sub.empty() && sub.back() == '\n') sub.pop_back();
                    if (!sub.empty())
                    {
                        size_t pos = 0;
                        while (pos <= sub.size())
                        {
                            const auto nl   = sub.find('\n', pos);
                            const auto end  = nl == std::string::npos ? sub.size() : nl;
                            const auto line = std::string_view{sub}.substr(pos, end - pos);
                            if (line.empty())
                            {
                                out.append(">\n");
                            }
                            else
                            {
                                out.append("> ");
                                out.append(line);
                                out.push_back('\n');
                            }
                            if (nl == std::string::npos) break;
                            pos = nl + 1;
                        }
                        out.push_back('\n');
                    }
                    break;
                }
                case block_kind::poem:
                {
                    render_md_blocks(b.poem_title, ctx, out);
                    render_md_blocks(b.poem_epigraphs, ctx, out);
                    for (const auto& stanza : b.stanzas)
                    {
                        render_md_blocks(stanza.title, ctx, out);
                        render_md_blocks(stanza.subtitles, ctx, out);
                        for (size_t i = 0; i < stanza.lines.size(); ++i)
                        {
                            out.append(escape_md_paragraph_start(render_md_inlines(stanza.lines[i], ctx)));
                            if (i + 1 < stanza.lines.size())
                            {
                                out.append("  \n");
                            }
                            else
                            {
                                out.append("\n\n");
                            }
                        }
                    }
                    render_md_blocks(b.poem_tail, ctx, out);
                    break;
                }
                case block_kind::table:
                {
                    if (b.rows.empty()) break;

                    size_t col_count = 0;
                    for (const auto& r : b.rows)
                    {
                        col_count = std::max(col_count, r.cells.size());
                    }
                    if (col_count == 0) break;

                    const bool first_row_is_header = std::ranges::any_of(
                        b.rows.front().cells, [](const fb2_table_cell& cell) { return cell.is_header; });

                    auto emit_row = [&](const fb2_table_row& row)
                    {
                        out.push_back('|');
                        for (size_t c = 0; c < col_count; ++c)
                        {
                            out.push_back(' ');
                            if (c < row.cells.size())
                            {
                                out.append(escape_md_table_cell(render_md_inlines(row.cells[c].inlines, ctx)));
                            }
                            out.append(" |");
                        }
                        out.push_back('\n');
                    };

                    auto emit_sep = [&]()
                    {
                        out.push_back('|');
                        for (size_t c = 0; c < col_count; ++c)
                        {
                            out.append(" --- |");
                        }
                        out.push_back('\n');
                    };

                    if (first_row_is_header)
                    {
                        emit_row(b.rows.front());
                        emit_sep();
                        for (size_t r = 1; r < b.rows.size(); ++r)
                        {
                            emit_row(b.rows[r]);
                        }
                    }
                    else
                    {
                        // Synthesize empty GFM header so headerless FB2 tables remain valid GFM without
                        // losing or mis-styling the first data row.
                        out.push_back('|');
                        for (size_t c = 0; c < col_count; ++c)
                        {
                            out.append("  |");
                        }
                        out.push_back('\n');
                        emit_sep();
                        for (const auto& row : b.rows)
                        {
                            emit_row(row);
                        }
                    }
                    out.push_back('\n');
                    break;
                }
                }
            }
        }

        void render_md_section(const fb2_section& sec, const md_context& ctx, std::string& out, const int depth)
        {
            if (!sec.title_lines.empty())
            {
                const int level = std::clamp(depth, 1, 6);
                out.append(static_cast<size_t>(level), '#');
                out.push_back(' ');
                out.append(escape_md_text(join_strings(sec.title_lines, " — ")));
                out.append("\n\n");
            }

            render_md_blocks(sec.blocks, ctx, out);

            for (const auto& sub : sec.subsections)
            {
                render_md_section(sub, ctx, out, depth + 1);
            }
        }
    }

    std::string render_txt(const fb2_document& doc)
    {
        std::string out;
        out.reserve(64 * 1024);

        if (!doc.meta.title.empty())
        {
            out.append(doc.meta.title);
            out.push_back('\n');
        }
        if (!doc.meta.authors.empty())
        {
            out.append(join_strings(doc.meta.authors, ", "));
            out.push_back('\n');
        }
        if (!doc.meta.series.empty())
        {
            out.append(doc.meta.series);
            if (!doc.meta.series_index.empty())
            {
                out.append(" #");
                out.append(doc.meta.series_index);
            }
            out.push_back('\n');
        }
        if (!out.empty())
        {
            out.append("========================================\n\n");
        }

        if (!doc.meta.annotation.empty())
        {
            render_txt_blocks(doc.meta.annotation, out);
            out.append("----------------------------------------\n\n");
        }

        for (const auto& body : doc.bodies)
        {
            if (!body.title_lines.empty())
            {
                for (const auto& line : body.title_lines)
                {
                    out.append(line);
                    out.push_back('\n');
                }
                out.append("========================================\n\n");
            }
            render_txt_blocks(body.preamble, out);
            for (const auto& sec : body.sections)
            {
                render_txt_section(sec, out);
            }
        }

        if (!doc.notes.empty())
        {
            out.append("========================================\nNotes\n========================================\n\n");
            for (const auto& note : doc.notes)
            {
                out.append("[");
                out.append(note.title.empty() ? note.id : note.title);
                out.append("]\n");
                render_txt_blocks(note.blocks, out, "  ");
            }
        }

        return out;
    }

    std::string render_markdown(const fb2_document& doc)
    {
        md_context ctx{doc};
        ctx.build_note_ids();

        std::string out;
        out.reserve(64 * 1024);

        // YAML front matter.
        out.append("---\n");
        if (!doc.meta.title.empty())
        {
            out.append("title: ");
            out.append(yaml_quote(doc.meta.title));
            out.push_back('\n');
        }
        if (!doc.meta.authors.empty())
        {
            out.append("authors:\n");
            for (const auto& a : doc.meta.authors)
            {
                out.append("  - ");
                out.append(yaml_quote(a));
                out.push_back('\n');
            }
        }
        if (!doc.meta.series.empty())
        {
            out.append("series: ");
            out.append(yaml_quote(doc.meta.series));
            out.push_back('\n');
            if (!doc.meta.series_index.empty())
            {
                out.append("series_index: ");
                out.append(yaml_quote(doc.meta.series_index));
                out.push_back('\n');
            }
        }
        if (!doc.meta.lang.empty())
        {
            out.append("lang: ");
            out.append(yaml_quote(doc.meta.lang));
            out.push_back('\n');
        }
        if (!doc.meta.date.empty())
        {
            out.append("date: ");
            out.append(yaml_quote(doc.meta.date));
            out.push_back('\n');
        }
        if (!doc.meta.genres.empty())
        {
            out.append("genres:\n");
            for (const auto& g : doc.meta.genres)
            {
                out.append("  - ");
                out.append(yaml_quote(g));
                out.push_back('\n');
            }
        }
        if (!doc.meta.isbn.empty())
        {
            out.append("isbn: ");
            out.append(yaml_quote(doc.meta.isbn));
            out.push_back('\n');
        }
        out.append("---\n\n");

        if (!doc.meta.title.empty())
        {
            out.append("# ");
            out.append(escape_md_text(doc.meta.title));
            out.append("\n\n");
        }

        if (!doc.meta.annotation.empty())
        {
            fb2_block annot_quote;
            annot_quote.kind     = block_kind::cite;
            annot_quote.children = doc.meta.annotation;
            std::array<fb2_block, 1> wrap{std::move(annot_quote)};
            render_md_blocks(wrap, ctx, out);
        }

        for (const auto& body : doc.bodies)
        {
            if (!body.title_lines.empty())
            {
                const std::string body_title = join_strings(body.title_lines, " — ");
                if (body_title != doc.meta.title)
                {
                    out.append("## ");
                    out.append(escape_md_text(body_title));
                    out.append("\n\n");
                }
            }
            render_md_blocks(body.preamble, ctx, out);
            for (const auto& sec : body.sections)
            {
                render_md_section(sec, ctx, out, 2);
            }
        }

        if (!doc.notes.empty())
        {
            out.append("---\n\n");
            for (size_t i = 0; i < doc.notes.size(); ++i)
            {
                if (ctx.note_ids[i].empty())
                {
                    continue;
                }
                const auto& note  = doc.notes[i];
                const auto& md_id = ctx.note_ids[i];
                std::string body;
                render_md_blocks(note.blocks, ctx, body);
                while (!body.empty() && body.back() == '\n') body.pop_back();

                out.append("[^");
                out.append(md_id);
                out.append("]: ");

                if (body.empty())
                {
                    out.append(escape_md_text(note.title));
                    out.append("\n\n");
                }
                else
                {
                    // Multi-paragraph footnotes require 4-space continuation indentation in Markdown.
                    size_t pos        = 0;
                    bool   first_line = true;
                    while (pos <= body.size())
                    {
                        const auto nl   = body.find('\n', pos);
                        const auto end  = nl == std::string::npos ? body.size() : nl;
                        const auto line = std::string_view{body}.substr(pos, end - pos);
                        if (first_line)
                        {
                            out.append(line);
                            out.push_back('\n');
                            first_line = false;
                        }
                        else if (line.empty())
                        {
                            out.push_back('\n');
                        }
                        else
                        {
                            out.append("    ");
                            out.append(line);
                            out.push_back('\n');
                        }
                        if (nl == std::string::npos) break;
                        pos = nl + 1;
                    }
                    out.push_back('\n');
                }
            }
        }

        return out;
    }
}
