#include "pch.hpp"

#include "ui/MainFrame.hpp"

#include "version.h"

#include "ui/AppPaths.hpp"
#include "ui/BookListCtrl.hpp"
#include "ui/BookSort.hpp"
#include "ui/CoverService.hpp"
#include "ui/ExportService.hpp"
#include "ui/FacetIndex.hpp"
#include "ui/FacetSidebar.hpp"
#include "ui/Format.hpp"
#include "ui/Genres.hpp"
#include "ui/I18n.hpp"
#include "ui/Icons.hpp"
#include "ui/OpdsDialog.hpp"
#include "ui/SearchService.hpp"
#include "ui/SettingsDialog.hpp"
#include "ui/TactileControls.hpp"

#include "books_export.hpp"

#include "inpx/index_cache.hpp"
#include "inpx/inpx_loader.hpp"

#include <wx/clipbrd.h>
#include <wx/config.h>
#include <wx/dirdlg.h>
#include <wx/dnd.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/iconbndl.h>
#include <wx/listbox.h>
#ifdef __WXGTK__
#include <wx/generic/msgdlgg.h>
#else
#include <wx/msgdlg.h>
#endif
#include <wx/settings.h>
#include <wx/srchctrl.h>
#include <wx/statbmp.h>
#include <wx/stdpaths.h>
#include <wx/textdlg.h>
#include <wx/textentry.h>

#ifndef _WIN32
#include <unistd.h>
#endif
#include <wx/utils.h>
#include <wx/wupdlock.h>

wxDEFINE_EVENT(EVT_LIBRARY_LOADED, wxThreadEvent);

namespace
{
    struct load_result
    {
        std::filesystem::path                              path;
        std::filesystem::path                              cache_path;
        std::shared_ptr<litrealm::book_collection>         collection;
        std::vector<const litrealm::book_item*>            catalog;
        std::shared_ptr<const ui::edition_group_map>       edition_groups;
        size_t                                             hidden_duplicates{};
        std::string                                        collection_key;
        std::shared_ptr<const litrealm::user_library_view> user_view;
        std::vector<std::pair<litrealm::book_item::book_id, litrealm::book_item::book_id>> remapped_libids;
        std::string                                        error;
        ui::sort_spec                                      sort{};
        litrealm::books_filter                             filter{litrealm::books_filter::active};
        bool                                               hide_duplicates{};
        bool                                               from_cache{};
    };

    bool same_library(const wxString& saved_path, const std::filesystem::path& path)
    {
        if (saved_path == ui::to_wx_string(path))
        {
            return true;
        }

        std::error_code ec;
        return std::filesystem::equivalent(ui::to_fs_path(saved_path), path, ec);
    }

    wxString url_encode_utf8(const std::string_view text)
    {
        static constexpr char hex[] = "0123456789ABCDEF";
        std::string           out;
        out.reserve(text.size() * 2);

        for (unsigned char c : text)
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

        return wxString::FromAscii(out.data(), out.size());
    }

    std::string url_decode_utf8(const std::string_view text)
    {
        auto hex_val = [](const char c) -> int
        {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };

        std::string out;
        out.reserve(text.size());

        for (size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == '%' && i + 2 < text.size())
            {
                const int hi = hex_val(text[i + 1]);
                const int lo = hex_val(text[i + 2]);

                if (hi >= 0 && lo >= 0)
                {
                    out.push_back(static_cast<char>((hi << 4) | lo));
                    i += 2;
                    continue;
                }
            }

            out.push_back(text[i]);
        }

        return out;
    }

    constexpr size_t batch_export_confirm_threshold = 50;

    std::vector<wxString> parse_reader_args(const wxString& args_text, const wxString& file_path)
    {
        std::vector<wxString> result;
        wxString              current;
        bool                  in_token     = false;
        wxChar                quote        = 0;
        bool                  had_file_var = false;

        auto push_token = [&]
        {
            if (current.Find("{file}") != wxNOT_FOUND)
            {
                current.Replace("{file}", file_path);
                had_file_var = true;
            }
            result.push_back(std::move(current));
            current.clear();
            in_token = false;
        };

        for (size_t i = 0; i < args_text.size(); ++i)
        {
            const wxChar ch = args_text[i];
            if (quote != 0)
            {
                if (ch == quote)
                {
                    quote = 0;
                }
                else
                {
                    current.Append(ch);
                }
                continue;
            }

            if (ch == '"' || ch == '\'')
            {
                quote    = ch;
                in_token = true;
            }
            else if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
            {
                if (in_token)
                {
                    push_token();
                }
            }
            else
            {
                current.Append(ch);
                in_token = true;
            }
        }

        if (in_token)
        {
            push_token();
        }

        if (!had_file_var)
        {
            result.push_back(file_path);
        }

        return result;
    }

#ifdef _WIN32
    std::wstring quote_win32_arg(const std::wstring& arg)
    {
        if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos)
        {
            return arg;
        }
        std::wstring out;
        out.push_back(L'"');
        for (size_t i = 0; i < arg.size(); ++i)
        {
            size_t backslashes = 0;
            while (i < arg.size() && arg[i] == L'\\')
            {
                ++backslashes;
                ++i;
            }
            if (i == arg.size())
            {
                out.append(backslashes * 2, L'\\');
                break;
            }
            if (arg[i] == L'"')
            {
                out.append(backslashes * 2 + 1, L'\\');
                out.push_back(L'"');
            }
            else
            {
                out.append(backslashes, L'\\');
                out.push_back(arg[i]);
            }
        }
        out.push_back(L'"');
        return out;
    }
#endif

    bool query_uses_user_metadata(const std::string_view query)
    {
        const auto parsed = litrealm::parse_search_query(query);
        for (const auto& branch : parsed.branches)
        {
            for (const auto& clause : branch.clauses)
            {
                switch (clause.field)
                {
                case litrealm::query_field::fav:
                case litrealm::query_field::status:
                case litrealm::query_field::shelf:
                case litrealm::query_field::urate:
                case litrealm::query_field::has:
                    return true;
                default:
                    break;
                }
            }
        }
        return false;
    }

    bool launch_external_reader(const wxString& reader_path, const wxString& reader_args, const std::filesystem::path& file_path)
    {
        wxString trimmed_reader = reader_path;
        trimmed_reader.Trim(true);
        trimmed_reader.Trim(false);
        if (trimmed_reader.size() >= 2 && trimmed_reader.StartsWith("\"") && trimmed_reader.EndsWith("\""))
        {
            trimmed_reader = trimmed_reader.Mid(1, trimmed_reader.size() - 2);
        }
        if (trimmed_reader.empty())
        {
            return false;
        }

        const wxString file_str = ui::to_wx_string(file_path);
        const auto     args     = parse_reader_args(reader_args, file_str);

#ifdef _WIN32
        const std::wstring exe_w = trimmed_reader.ToStdWstring();
        std::wstring       cmd   = quote_win32_arg(exe_w);
        for (const auto& a : args)
        {
            cmd.push_back(L' ');
            cmd.append(quote_win32_arg(a.ToStdWstring()));
        }

        STARTUPINFOW        si{};
        PROCESS_INFORMATION pi{};
        si.cb = sizeof(si);
        std::vector<wchar_t> mutable_cmd(cmd.begin(), cmd.end());
        mutable_cmd.push_back(L'\0');

        const bool     has_sep = (exe_w.find(L'\\') != std::wstring::npos || exe_w.find(L'/') != std::wstring::npos);
        const wchar_t* app_name = has_sep ? exe_w.c_str() : nullptr;

        const BOOL ok = ::CreateProcessW(
            app_name,
            mutable_cmd.data(),
            nullptr,
            nullptr,
            FALSE,
            0,
            nullptr,
            nullptr,
            &si,
            &pi);
        if (ok)
        {
            ::CloseHandle(pi.hProcess);
            ::CloseHandle(pi.hThread);
            return true;
        }
        return false;
#else
        // Verify executable exists before wxExecute (which forks and returns child PID even if execvp fails).
        const std::string exe_utf8 = trimmed_reader.ToStdString(wxConvUTF8);
        bool              exec_ok  = false;
        if (exe_utf8.find('/') != std::string::npos)
        {
            exec_ok = (::access(exe_utf8.c_str(), X_OK) == 0);
        }
        else if (const char* path_env = std::getenv("PATH"))
        {
            std::string_view rem{path_env};
            while (!rem.empty())
            {
                const size_t sep   = rem.find(':');
                const auto   entry = (sep == std::string_view::npos) ? rem : rem.substr(0, sep);
                std::string  cand  = entry.empty() ? exe_utf8 : (std::string{entry} + "/" + exe_utf8);
                if (::access(cand.c_str(), X_OK) == 0)
                {
                    exec_ok = true;
                    break;
                }
                if (sep == std::string_view::npos) break;
                rem.remove_prefix(sep + 1);
            }
        }
        if (!exec_ok)
        {
            return false;
        }

        std::vector<std::wstring> owned;
        owned.reserve(args.size() + 1);
        owned.push_back(trimmed_reader.ToStdWstring());
        for (const auto& a : args)
        {
            owned.push_back(a.ToStdWstring());
        }
        std::vector<const wchar_t*> argv;
        argv.reserve(owned.size() + 1);
        for (const auto& s : owned)
        {
            argv.push_back(s.c_str());
        }
        argv.push_back(nullptr);
        return wxExecute(argv.data(), wxEXEC_ASYNC) != 0;
#endif
    }

    bool is_descendant_or_self(const wxWindow* focus, const wxWindow* ancestor)
    {
        for (const wxWindow* w = focus; w != nullptr; w = w->GetParent())
        {
            if (w == ancestor)
            {
                return true;
            }
        }

        return false;
    }

    wxString escape_menu_label(wxString text)
    {
        text.Replace("&", "&&");
        return text;
    }

    void show_message_with_icon(wxWindow* parent, const wxString& message, const wxString& caption, const long style)
    {
#ifdef __WXGTK__
        // GTK 3.12+ GtkMessageDialog hides icons per GNOME HIG; wxGenericMessageDialog renders
        // the standard theme icon.
        wxGenericMessageDialog dialog{parent, message, caption, style};
        dialog.ShowModal();
#else
        wxMessageBox(message, caption, style, parent);
#endif
    }

    // Shows a summary dialog with "Open folder" (Yes) and "Close" (No) buttons; returns true if user clicked Open folder.
    bool show_export_summary_dialog(wxWindow* parent, const wxString& message, const wxString& caption, const long icon_flag)
    {
#ifdef __WXGTK__
        wxGenericMessageDialog dialog{parent, message, caption, wxYES_NO | wxNO_DEFAULT | icon_flag};
#else
        wxMessageDialog dialog{parent, message, caption, wxYES_NO | wxNO_DEFAULT | icon_flag};
#endif
        dialog.SetYesNoLabels(_("Open folder"), _("Close"));
        return dialog.ShowModal() == wxID_YES;
    }

    class InpxDropTarget final : public wxFileDropTarget
    {
    public:
        explicit InpxDropTarget(std::function<void(const std::filesystem::path&)> on_inpx,
                                std::function<void()>                             on_invalid) :
            m_on_inpx{std::move(on_inpx)}, m_on_invalid{std::move(on_invalid)}
        {
        }

        bool OnDropFiles(wxCoord, wxCoord, const wxArrayString& filenames) override
        {
            if (filenames.size() == 1)
            {
                const auto path = ui::to_fs_path(filenames[0]);
                std::string ext = litrealm::path_to_utf8(path.extension());
                for (char& c : ext)
                {
                    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                }
                if (ext == ".inpx")
                {
                    if (m_on_inpx) m_on_inpx(path);
                    return true;
                }
            }
            if (m_on_invalid) m_on_invalid();
            return false;
        }

    private:
        std::function<void(const std::filesystem::path&)> m_on_inpx;
        std::function<void()>                             m_on_invalid;
    };

    std::vector<ui::sort_column> parse_visible_columns_str(const std::string_view encoded)
    {
        std::vector<ui::sort_column> cols;
        size_t                       pos = 0;
        while (pos < encoded.size())
        {
            const size_t next = encoded.find(',', pos);
            const auto   part = encoded.substr(pos, next == std::string_view::npos ? encoded.size() - pos : next - pos);
            if (const auto col = ui::parse_sort_column(part))
            {
                if (std::ranges::find(cols, *col) == cols.end())
                {
                    cols.push_back(*col);
                }
            }
            if (next == std::string_view::npos) break;
            pos = next + 1;
        }
        return cols;
    }

    std::string format_visible_columns_str(const std::vector<ui::sort_column>& cols)
    {
        std::string out;
        for (size_t i = 0; i < cols.size(); ++i)
        {
            if (i > 0) out.push_back(',');
            out.append(ui::sort_column_key(cols[i]));
        }
        return out;
    }

    void show_search_syntax_dialog(wxWindow* parent, const ui::theme_palette& palette)
    {
        wxDialog dlg{parent,
                     wxID_ANY,
                     _("Search syntax and shortcuts"),
                     wxDefaultPosition,
                     parent->FromDIP(wxSize(580, 540)),
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER};

        auto* sizer = new wxBoxSizer(wxVERTICAL);
        auto* html  = new wxHtmlWindow(&dlg, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxHW_SCROLLBAR_AUTO | wxBORDER_NONE);
        html->SetBorders(14);

        const wxString bg   = palette.inspector_bg.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString fg   = palette.inspector_text.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString mut  = palette.inspector_muted.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString link = palette.inspector_link.GetAsString(wxC2S_HTML_SYNTAX);

        wxString body;
        body += "<html><body bgcolor=\"" + bg + "\" text=\"" + fg + "\" link=\"" + link + "\">";
        body += "<h3>" + ui::html_escape(_("Search operators")) + "</h3>";
        body += "<p><font color=\"" + mut + "\">"
                + ui::html_escape(_("While typing, each plain word needs at least 3 characters; press Enter to search 1-2 character words (matched at word boundaries). Prefix any clause with '-' to exclude, use uppercase OR between branches, and wrap multi-word values in quotes."))
                + "</font></p>";
        body += "<table cellpadding=\"4\" cellspacing=\"0\" width=\"100%\">";
        auto add_op = [&](const wxString& syntax, const wxString& desc)
        {
            body += "<tr><td nowrap><code><b>" + ui::html_escape(syntax) + "</b></code></td><td>" + ui::html_escape(desc) + "</td></tr>";
        };
        add_op("author:\"Name\"", _("Match author name (short initials allowed with full name)"));
        add_op("title:\"Words\"", _("Match book title"));
        add_op("series:\"Name\"", _("Match series name"));
        add_op("genre:sf_fantasy", _("Filter by genre code"));
        add_op("genre_group:sf", _("Filter by top-level genre group"));
        add_op("lang:ru", _("Filter by language code"));
        add_op("ext:fb2", _("Filter by file extension"));
        add_op("year:2015..2025", _("Publication year or range (2020.., ..2010, 2018)"));
        add_op("rate:4..5", _("Rating value or range (0..5)"));
        add_op("size:100k..2m", _("File size or range (units: b, k/kb, m/mb, g/gb)"));
        add_op("libid:12345", _("Match exact library book ID"));
        add_op("fav:1", _("Filter favorite books (fav:1 or fav:0)"));
        add_op("status:reading", _("Filter by reading status (want, reading, read, none)"));
        add_op("shelf:\"Name\"", _("Filter by user shelf"));
        add_op("urate:4..5", _("Filter by personal rating (0..5)"));
        add_op("has:note", _("Books with a personal note"));
        add_op("A B OR C D", _("Match either branch (uppercase OR outside quotes)"));
        add_op("-genre:love", _("Exclude matching books"));
        body += "</table>";

        body += "<h3>" + ui::html_escape(_("Keyboard shortcuts")) + "</h3>";
        body += "<table cellpadding=\"4\" cellspacing=\"0\" width=\"100%\">";
        add_op("Ctrl+F, /", _("Focus search field"));
        add_op("Enter", _("Run search immediately (including 1-2 character words)"));
        add_op("Esc", _("Clear search or return focus to book list"));
        add_op("Down", _("Move from search field to book list"));
        add_op("Ctrl+A", _("Select all visible books in the list"));
        add_op("Ctrl+B", _("Toggle navigation panel"));
        add_op("Ctrl+D", _("Toggle favorite for selected book(s)"));
        add_op("Alt+Left / Alt+Right", _("Navigate search history"));
        add_op("Ctrl+O", _("Open INPX library"));
        add_op("Ctrl+S", _("Save selected book(s)"));
        add_op("Ctrl+Shift+S", _("Save selected book(s) to another folder"));
        add_op("Ctrl+Enter", _("Open selected book in configured/system reader"));
        add_op("Ctrl+Shift+O", _("Open configured output folder"));
        add_op("Ctrl+,", _("Open Settings"));
        add_op("F1", _("Show this help"));
        body += "</table></body></html>";

        html->SetPage(body);
        sizer->Add(html, 1, wxEXPAND);

        auto* btn_row = new wxBoxSizer(wxHORIZONTAL);
        auto* close   = new wxButton(&dlg, wxID_OK, _("Close"));
        close->SetDefault();
        btn_row->AddStretchSpacer(1);
        btn_row->Add(close, 0, wxALL, dlg.FromDIP(10));
        sizer->Add(btn_row, 0, wxEXPAND);

        dlg.SetSizer(sizer);
        dlg.SetEscapeId(wxID_OK);
        dlg.CentreOnParent();
        dlg.ShowModal();
    }

    void show_about_dialog(wxWindow* parent)
    {
        wxDialog dlg{parent,
                     wxID_ANY,
                     _("About LitRealm"),
                     wxDefaultPosition,
                     wxDefaultSize,
                     wxDEFAULT_DIALOG_STYLE};

        auto* root = new wxBoxSizer(wxVERTICAL);
        auto* top  = new wxBoxSizer(wxHORIZONTAL);

        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        const auto       icon_path = ui::resolve_assets_dir(ui::to_fs_path(executable.GetPath())) / "LitRealm_128x128.png";
        {
            wxLogNull no_log;
            wxImage   img;
            if (img.LoadFile(ui::to_wx_string(icon_path), wxBITMAP_TYPE_PNG) && img.IsOk())
            {
                const int    sz   = dlg.FromDIP(64);
                const wxSize phys = dlg.ToPhys(wxSize(sz, sz));
                wxBitmap     bmp(img.Scale(std::max(1, phys.x), std::max(1, phys.y), wxIMAGE_QUALITY_HIGH),
                                 wxBITMAP_SCREEN_DEPTH,
                                 dlg.GetContentScaleFactor());
                auto*        sb = new wxStaticBitmap(&dlg, wxID_ANY, bmp);
                sb->SetMinSize(wxSize(sz, sz));
                top->Add(sb, 0, wxALIGN_TOP | wxRIGHT, dlg.FromDIP(14));
            }
        }

        auto* info = new wxBoxSizer(wxVERTICAL);
        auto* name = new wxStaticText(&dlg, wxID_ANY, wxString::FromUTF8("LitRealm " LITREALM_VERSION));
        wxFont nf  = name->GetFont();
        nf.SetPointSize(nf.GetPointSize() + 5);
        nf.MakeBold();
        name->SetFont(nf);
        info->Add(name, 0, wxBOTTOM, dlg.FromDIP(4));

        auto* desc = new wxStaticText(&dlg, wxID_ANY,
                                      _("A fast desktop browser and converter for local INPX book libraries."));
        desc->Wrap(dlg.FromDIP(340));
        info->Add(desc, 0, wxBOTTOM, dlg.FromDIP(8));

        auto* formats = new wxStaticText(&dlg, wxID_ANY,
                                         _("Native export formats: Original, FB2.ZIP, EPUB 2, EPUB 3, KEPUB, KEPUB 3, TXT, Markdown."));
        wxFont sf = formats->GetFont();
        sf.MakeSmaller();
        formats->SetFont(sf);
        formats->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
        formats->Wrap(dlg.FromDIP(340));
        info->Add(formats, 0, wxBOTTOM, dlg.FromDIP(10));

        auto* meta     = new wxFlexGridSizer(2, dlg.FromDIP(3), dlg.FromDIP(10));
        auto  add_meta = [&](const wxString& label, const wxString& value)
        {
            auto* k = new wxStaticText(&dlg, wxID_ANY, label);
            k->SetFont(sf);
            k->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
            auto* v = new wxStaticText(&dlg, wxID_ANY, value);
            v->SetFont(sf);
            meta->Add(k, 0, wxALIGN_CENTER_VERTICAL);
            meta->Add(v, 0, wxALIGN_CENTER_VERTICAL);
        };
        add_meta(_("Version:"), wxString::FromUTF8(LITREALM_VERSION));
        add_meta(_("Commit:"), wxString::FromUTF8(LITREALM_GIT_REVISION));
        add_meta(_("Built:"), wxString::FromUTF8(LITREALM_BUILD_TIMESTAMP));
        add_meta(_("Author:"), wxString::FromUTF8(LITREALM_AUTHOR));
        add_meta(_("License:"), wxString::FromUTF8(LITREALM_LICENSE));
        info->Add(meta, 0, wxEXPAND);

        top->Add(info, 1, wxEXPAND);
        root->Add(top, 1, wxEXPAND | wxALL, dlg.FromDIP(16));

        auto* btn_row = new wxBoxSizer(wxHORIZONTAL);
        auto* ok_btn  = new wxButton(&dlg, wxID_OK, _("Close"));
        ok_btn->SetDefault();
        btn_row->AddStretchSpacer(1);
        btn_row->Add(ok_btn, 0, wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(12));
        root->Add(btn_row, 0, wxEXPAND);

        dlg.SetSizerAndFit(root);
        dlg.SetEscapeId(wxID_OK);
        dlg.CentreOnParent();
        dlg.ShowModal();
    }
}

namespace ui
{
    MainFrame::MainFrame() :
        wxFrame(nullptr, wxID_ANY, "LitRealm", wxDefaultPosition, wxDefaultSize, wxDEFAULT_FRAME_STYLE | wxTAB_TRAVERSAL)
    {
        SetMinSize(FromDIP(wxSize(760, 480)));
        SetSize(FromDIP(wxSize(1120, 720)));
        Centre(wxBOTH);

        // Load multi-size window icons.
        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        {
            wxLogNull    no_log;
            const auto   assets_dir = resolve_assets_dir(to_fs_path(executable.GetPath()));
            wxIconBundle icons;

            for (const int size : {16, 32, 48, 64, 128, 256})
            {
                const auto icon_path = assets_dir / std::format("LitRealm_{0}x{0}.png", size);
                if (wxIcon icon{to_wx_string(icon_path), wxBITMAP_TYPE_PNG}; icon.IsOk())
                {
                    icons.AddIcon(icon);
                }
            }

            if (icons.IsEmpty())
            {
                icons.AddIcon(to_wx_string(assets_dir / "LitRealm.ico"), wxBITMAP_TYPE_ANY);
            }

            if (!icons.IsEmpty())
            {
                SetIcons(icons);
            }
        }

        m_genre_labels = std::make_shared<const genre_label_map>(build_localized_genre_map());

        build_menus();
        build_layout();

        auto make_drop_target = [this]()
        {
            return new InpxDropTarget(
                [this](const std::filesystem::path& p) { CallAfter([this, p] { request_library(p); }); },
                [this]() { set_status_message(_("Drop a single .inpx library file to open it")); });
        };
        SetDropTarget(make_drop_target());
        m_list->SetDropTarget(make_drop_target());
        m_details->SetDropTarget(make_drop_target());

        // Restore saved window geometry and splitter position AFTER SplitVertically().
        wxPersistentRegisterAndRestore(this, "MainFrame");
        wxPersistentRegisterAndRestore(m_splitter, "MainSplitter");

        m_search_timer.SetOwner(this, ID_SEARCH_TIMER);
        m_load_timer.SetOwner(this, ID_LOAD_TIMER);
        m_cover_timer.SetOwner(this, ID_COVER_TIMER);
        m_banner_timer.SetOwner(this, ID_BANNER_TIMER);

        m_search_service = std::make_unique<SearchService>(this);
        m_cover_service  = std::make_unique<CoverService>(this);
        m_export_service = std::make_unique<ExportService>(this);
        m_facet_index    = std::make_unique<FacetIndex>(this);

        // Load persisted preferences and perform one-time legacy view/show_deleted migration.
        wxConfigBase* config = wxConfigBase::Get();

        wxString theme_key;
        config->Read("ui/theme", &theme_key, "system");
        m_theme_mode = parse_theme_mode(theme_key.ToStdString(wxConvUTF8));

        wxString dbl_key;
        config->Read("ui/double_click_action", &dbl_key, "save");
        m_double_click = parse_double_click_action(dbl_key.ToStdString(wxConvUTF8));

        std::optional<bool> legacy_show_deleted;
        if (config->HasEntry("view/show_deleted"))
        {
            long val = 0;
            config->Read("view/show_deleted", &val, 0);
            legacy_show_deleted = (val != 0);
        }
        wxString raw_filter;
        config->Read("view/book_filter", &raw_filter, "");
        m_filter = migrate_legacy_book_filter(legacy_show_deleted, raw_filter.ToStdString(wxConvUTF8));
        if (legacy_show_deleted.has_value())
        {
            config->Write("view/book_filter", from_utf8(book_filter_mode_key(m_filter)));
            config->DeleteEntry("view/show_deleted");
            config->Flush();
        }

        long sort_col = 0;
        config->Read("view/sort_column", &sort_col, 0);
        if (sort_col >= 0 && sort_col < static_cast<long>(sort_column_count))
        {
            m_sort_spec.column = static_cast<sort_column>(sort_col);
        }

        long sort_asc = 1;
        config->Read("view/sort_ascending", &sort_asc, 1);
        m_sort_spec.ascending = sort_asc != 0;

        bool hide_dups = false;
        config->Read("view/hide_duplicates", &hide_dups, false);
        m_hide_duplicates = hide_dups;

        bool sidebar_vis = false;
        config->Read("view/sidebar_visible", &sidebar_vis, false);
        long sidebar_w = FromDIP(230);
        config->Read("view/sidebar_width", &sidebar_w, FromDIP(230));
        m_sidebar_width = static_cast<int>(std::clamp<long>(sidebar_w, FromDIP(180), FromDIP(500)));
        apply_sidebar_visibility(sidebar_vis, false);

        wxString saved_visible_cols;
        if (config->Read("view/visible_columns", &saved_visible_cols) && !saved_visible_cols.empty())
        {
            auto cols = parse_visible_columns_str(saved_visible_cols.ToStdString(wxConvUTF8));
            if (!cols.empty())
            {
                m_list->set_visible_columns(std::move(cols));
            }
        }

        wxString saved_shares_v2;
        wxString saved_shares;
        if (config->Read("view/column_shares_v2", &saved_shares_v2))
        {
            if (const auto parsed = parse_column_shares_v2(saved_shares_v2.ToStdString(wxConvUTF8)))
            {
                m_list->set_all_column_shares(*parsed);
            }
        }
        else if (config->Read("view/column_shares", &saved_shares))
        {
            if (const auto parsed = parse_column_shares(saved_shares.ToStdString(wxConvUTF8)))
            {
                auto all = default_all_column_shares;
                for (size_t i = 0; i < 6; ++i)
                {
                    all[i] = (*parsed)[i];
                }
                m_list->set_all_column_shares(all);
            }
        }

        m_list->SetSortIndicator(m_sort_spec);
        sync_columns_menu();
        m_list->set_on_columns_changed(
            [this](const std::vector<sort_column>& visible, const std::array<int, sort_column_count>& shares)
            {
                save_column_settings(visible, shares);
            });

        load_recent_libraries();
        load_recent_and_saved_searches();
        load_user_library_store();

        m_toolbar->search_box()->Enable(false);
        m_list->Enable(false);

        // Bind menus & custom control events.
        Bind(wxEVT_MENU, &MainFrame::on_open_library, this, wxID_OPEN);
        Bind(wxEVT_MENU, &MainFrame::on_settings, this, wxID_PREFERENCES);
        Bind(wxEVT_MENU, &MainFrame::on_save_book, this, wxID_SAVE);
        Bind(wxEVT_MENU, &MainFrame::on_save_to_folder, this, ID_SAVE_TO_FOLDER);
        Bind(wxEVT_MENU, &MainFrame::on_open_book, this, ID_OPEN_BOOK);
        Bind(wxEVT_MENU, &MainFrame::on_open_output_folder, this, ID_OPEN_OUTPUT_FOLDER);
        Bind(wxEVT_MENU, &MainFrame::on_opds_server, this, ID_OPDS_SERVER);
        Bind(wxEVT_MENU, &MainFrame::on_clear_recent, this, ID_CLEAR_RECENT);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { on_filter_selected(book_filter_mode::active); }, ID_FILTER_ACTIVE);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { on_filter_selected(book_filter_mode::all); }, ID_FILTER_ALL);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { on_filter_selected(book_filter_mode::deleted); }, ID_FILTER_DELETED);
        Bind(wxEVT_MENU, &MainFrame::on_toggle_hide_duplicates, this, ID_HIDE_DUPLICATES);
        Bind(wxEVT_MENU, &MainFrame::on_toggle_sidebar, this, ID_TOGGLE_SIDEBAR);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { navigate_search_history(-1); }, ID_SEARCH_BACK);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { navigate_search_history(1); }, ID_SEARCH_FORWARD);
        Bind(wxEVT_MENU, &MainFrame::on_reset_columns, this, ID_RESET_COLUMNS);
        Bind(wxEVT_MENU, &MainFrame::on_search_help, this, ID_SEARCH_HELP);
        Bind(wxEVT_MENU, &MainFrame::on_about, this, wxID_ABOUT);
        Bind(wxEVT_MENU, &MainFrame::on_exit, this, wxID_EXIT);

        Bind(wxEVT_MENU,
             [this](wxCommandEvent& ev)
             {
                 const int idx = ev.GetId() - ID_MENU_SAVE_AS_FIRST;
                 const auto formats = litrealm::export_formats();
                 if (idx >= 0 && static_cast<size_t>(idx) < formats.size())
                 {
                     save_selected_book(formats[static_cast<size_t>(idx)].format);
                 }
             },
             ID_MENU_SAVE_AS_FIRST,
             ID_MENU_SAVE_AS_FIRST + static_cast<int>(litrealm::export_formats().size()) - 1);

        Bind(wxEVT_MENU,
             &MainFrame::on_recent_library,
             this,
             ID_RECENT_FIRST,
             ID_RECENT_FIRST + static_cast<int>(max_recent_libraries) - 1);

        Bind(wxEVT_MENU,
             [this](wxCommandEvent& ev)
             {
                 const int idx = ev.GetId() - ID_COL_TOGGLE_FIRST;
                 if (idx >= 0 && idx < static_cast<int>(sort_column_count))
                 {
                     toggle_column_visible(static_cast<sort_column>(idx));
                 }
             },
             ID_COL_TOGGLE_FIRST,
             ID_COL_TOGGLE_FIRST + static_cast<int>(sort_column_count) - 1);

        Bind(EVT_TACTILE_CLICK, &MainFrame::on_toggle_sidebar, this, ID_TOGGLE_SIDEBAR);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_open_library, this, wxID_OPEN);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_save_book, this, wxID_SAVE);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_open_output_folder, this, ID_OPEN_OUTPUT_FOLDER);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_settings, this, wxID_PREFERENCES);
        Bind(EVT_TACTILE_CLICK, [this](wxCommandEvent&) { navigate_search_history(-1); }, ID_SEARCH_BACK);
        Bind(EVT_TACTILE_CLICK, [this](wxCommandEvent&) { navigate_search_history(1); }, ID_SEARCH_FORWARD);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_open_book, this, ID_OPEN_BUTTON);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_save_book, this, ID_SAVE_BUTTON);
        Bind(EVT_TACTILE_DROPDOWN, &MainFrame::on_save_dropdown, this, ID_SAVE_BUTTON);
        Bind(EVT_TACTILE_CLICK,
             [this](wxCommandEvent&)
             {
                 if (m_selected_book)
                 {
                     toggle_favorite_books({m_selected_book});
                 }
             },
             ID_USER_FAV_BTN);
        Bind(EVT_TACTILE_CLICK, &MainFrame::on_user_shelves_click, this, ID_USER_SHELVES_BTN);
        Bind(EVT_TACTILE_CLICK,
             [this](wxCommandEvent&) { edit_note_selected_book(); },
             ID_USER_NOTE_BTN);
        Bind(wxEVT_CHOICE,
             [this](wxCommandEvent&)
             {
                 if (m_updating_user_bar || !m_selected_book) return;
                 const int sel = m_statusChoice->GetSelection();
                 if (sel >= 0 && sel <= 3)
                 {
                     set_status_books({m_selected_book}, static_cast<litrealm::reading_status>(sel));
                 }
             },
             ID_USER_STATUS_CHOICE);
        Bind(wxEVT_CHOICE,
             [this](wxCommandEvent&)
             {
                 if (m_updating_user_bar || !m_selected_book || !m_library) return;
                 const int sel    = m_userRatingChoice->GetSelection();
                 auto      entry  = m_user_store.get_entry(m_collection_key, *m_selected_book);
                 entry.user_rating = (sel >= 1 && sel <= 6) ? static_cast<int8_t>(sel - 1) : int8_t{-1};
                 m_user_store.set_entry(m_collection_key, std::move(entry));
                 persist_user_library_and_refresh();
             },
             ID_USER_RATING_CHOICE);
        Bind(EVT_SEGMENTED_CHANGE,
             [this](wxCommandEvent& ev) { on_filter_selected(static_cast<book_filter_mode>(ev.GetInt())); },
             ID_TOOLBAR_FILTER);
        Bind(EVT_SEARCH_HELP, &MainFrame::on_search_help, this, ID_SEARCH_BOX);
        Bind(EVT_SEARCH_HISTORY_MENU, &MainFrame::on_search_history_menu, this, ID_SEARCH_BOX);
        Bind(EVT_STATUS_FORMAT_CLICK, &MainFrame::on_status_format_click, this, ID_STATUS_BAR);
        Bind(EVT_STATUS_OPDS_CLICK, &MainFrame::on_opds_server, this, ID_STATUS_BAR);
        Bind(EVT_BANNER_OPEN_FOLDER, [this](wxCommandEvent&)
        {
            m_banner_timer.Stop();
            const auto folder = m_banner->folder();
            m_banner->dismiss();
            open_folder_path(folder);
        });
        Bind(EVT_BANNER_CANCEL, [this](wxCommandEvent&)
        {
            if (m_export_service)
            {
                m_export_service->cancel_current();
            }
            set_status_message(_("Cancelling export..."));
        });
        Bind(EVT_HERO_LINK_CLICK, &MainFrame::on_hero_link_clicked, this, ID_HERO_PANEL);

        Bind(wxEVT_TEXT, &MainFrame::on_search_text, this, ID_SEARCH_BOX);
        Bind(wxEVT_TEXT_ENTER, &MainFrame::on_search_enter, this, ID_SEARCH_BOX);
        Bind(wxEVT_SEARCHCTRL_CANCEL_BTN, &MainFrame::on_search_cancel, this, ID_SEARCH_BOX);
        Bind(wxEVT_TIMER, &MainFrame::on_search_timer, this, ID_SEARCH_TIMER);
        Bind(wxEVT_TIMER, &MainFrame::on_load_timer, this, ID_LOAD_TIMER);
        Bind(wxEVT_TIMER, &MainFrame::on_cover_timer, this, ID_COVER_TIMER);
        Bind(wxEVT_TIMER, &MainFrame::on_banner_timer, this, ID_BANNER_TIMER);
        Bind(EVT_SEARCH_RESULTS, &MainFrame::on_search_results, this);
        Bind(EVT_LIBRARY_LOADED, &MainFrame::on_library_loaded, this);
        Bind(EVT_COVER_READY, &MainFrame::on_cover_ready, this);
        Bind(EVT_EXPORT_PROGRESS, &MainFrame::on_export_progress, this);
        Bind(EVT_EXPORT_DONE, &MainFrame::on_export_done, this);
        Bind(EVT_FACETS_READY, &MainFrame::on_facets_ready, this);
        Bind(EVT_FACET_ACTIVATED, &MainFrame::on_facet_activated, this, ID_SIDEBAR_PANEL);
        Bind(EVT_FACET_TAB_NEEDED, &MainFrame::on_facet_tab_needed, this, ID_SIDEBAR_PANEL);
        Bind(wxEVT_SYS_COLOUR_CHANGED, &MainFrame::on_system_colour_changed, this);
        Bind(wxEVT_CHAR_HOOK, &MainFrame::on_char_hook, this);

        m_list->Bind(wxEVT_LIST_ITEM_SELECTED, &MainFrame::on_list_selected, this);
        m_list->Bind(wxEVT_LIST_ITEM_DESELECTED, &MainFrame::on_list_deselected, this);
        m_list->Bind(wxEVT_LIST_ITEM_ACTIVATED, &MainFrame::on_list_activated, this);
        m_list->Bind(wxEVT_LIST_COL_CLICK, &MainFrame::on_list_col_click, this);
        m_list->Bind(wxEVT_LIST_COL_RIGHT_CLICK, &MainFrame::on_list_col_right_click, this);
        m_list->Bind(wxEVT_LIST_ITEM_RIGHT_CLICK, &MainFrame::on_list_right_click, this);
        m_details->Bind(wxEVT_HTML_LINK_CLICKED, &MainFrame::on_details_link_clicked, this);
        m_details->Bind(wxEVT_HTML_CELL_HOVER, [this](wxHtmlCellEvent& ev)
        {
            const wxHtmlCell* cell = ev.GetCell();
            if (cell)
            {
                if (const wxHtmlLinkInfo* link = cell->GetLink())
                {
                    const wxString href = link->GetHref();
                    if (href.StartsWith("litrealm://genre/"))
                    {
                        const std::string code    = url_decode_utf8(litrealm::to_utf8(href.Mid(17)));
                        const wxString    display = genre_display_label(code);
                        const wxString    raw     = from_utf8(code);
                        m_details->SetToolTip(display != raw ? wxString::Format("%s (%s)", display, raw) : raw);
                        ev.Skip();
                        return;
                    }
                }
            }
            m_details->UnsetToolTip();
            ev.Skip();
        });
        m_details->Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent& ev)
        {
            m_details->UnsetToolTip();
            ev.Skip();
        });

        wxWindow* rows = m_list;
#ifdef __WXGTK__
        rows = m_list->GetTargetWindow(); // The generic list handles row clicks in its scroll target.
#endif
        rows->Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& event)
        {
            const long selected = m_list->GetSelectedBookIndex();
            int        flags    = 0;

            if (selected >= 0 && !m_loading && m_library && !event.HasModifiers()
                && m_list->HitTest(event.GetPosition(), flags) == selected)
            {
                if (const auto* book = m_list->GetBook(selected))
                {
                    remember_book(*book);
                }
            }

            event.Skip();
        });

        apply_theme();
        sync_filter_ui();
        update_action_states();
        set_placeholder();

        // Start OPDS server at launch ONLY when explicitly opted-in (zero overhead when off).
        if (const auto opds_cfg = load_opds_settings(); opds_cfg.auto_start)
        {
            m_opds_server = std::make_unique<litrealm::opds::opds_server>();
            if (const auto started = m_opds_server->start(opds_cfg.config); !started)
            {
                std::println("OPDS auto-start failed: {}", started.error());
            }
            sync_opds_status_badge();
        }
    }

    MainFrame::~MainFrame()
    {
        // Drop raw pointers into m_library before releasing the collection.
        m_list->SetBooks({});

        m_load_progress.cancel.store(true, std::memory_order_relaxed);
        m_cache_write_cancel.store(true, std::memory_order_relaxed);

        m_search_timer.Stop();
        m_load_timer.Stop();
        m_cover_timer.Stop();
        m_banner_timer.Stop();

        if (m_search_service)
        {
            m_search_service->stop();
        }
        if (m_cover_service)
        {
            m_cover_service->stop();
        }
        if (m_export_service)
        {
            m_export_service->stop();
        }
        if (m_facet_index)
        {
            m_facet_index->stop();
        }
        if (m_opds_server)
        {
            m_opds_server->stop();
        }
        if (m_load_thread.joinable())
        {
            m_load_thread.join();
        }
        if (m_cache_write_thread.joinable())
        {
            m_cache_write_thread.join();
        }
    }

    void MainFrame::build_menus()
    {
        auto* menu_bar = new wxMenuBar();

        // File menu.
        m_fileMenu = new wxMenu();
        m_fileMenu->Append(wxID_OPEN, _("Open...") + "\tCtrl+O");

        m_recent_menu = new wxMenu();
        m_fileMenu->AppendSubMenu(m_recent_menu, _("Recent libraries"));
        m_fileMenu->AppendSeparator();

        m_fileMenu->Append(ID_OPEN_BOOK, _("Open book") + "\tCtrl+Enter");
        m_fileMenu->Append(wxID_SAVE, _("Save book") + "\tCtrl+S");
        m_fileMenu->Append(ID_SAVE_TO_FOLDER, _("Save to folder...") + "\tCtrl+Shift+S");

        m_save_as_menu = new wxMenu();
        const auto formats = litrealm::export_formats();
        for (size_t i = 0; i < formats.size(); ++i)
        {
            const auto& info = formats[i];
            m_save_as_menu->Append(ID_MENU_SAVE_AS_FIRST + static_cast<int>(i),
                                   wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
        }
        m_fileMenu->AppendSubMenu(m_save_as_menu, _("Save as..."));

        m_fileMenu->Append(ID_OPEN_OUTPUT_FOLDER, _("Open output folder") + "\tCtrl+Shift+O");
        m_fileMenu->Append(ID_OPDS_SERVER, _("OPDS Server..."));
        m_fileMenu->AppendSeparator();
        m_fileMenu->Append(wxID_PREFERENCES, _("Settings...") + "\tCtrl+,");
        m_fileMenu->AppendSeparator();
#ifdef _WIN32
        m_fileMenu->Append(wxID_EXIT, _("Exit") + "\tAlt+F4");
#else
        m_fileMenu->Append(wxID_EXIT, _("Exit") + "\tCtrl+Q");
#endif
        menu_bar->Append(m_fileMenu, _("File"));

        // View menu.
        m_viewMenu = new wxMenu();
        m_viewMenu->AppendRadioItem(ID_FILTER_ACTIVE, _("Active only"));
        m_viewMenu->AppendRadioItem(ID_FILTER_ALL, _("All books"));
        m_viewMenu->AppendRadioItem(ID_FILTER_DELETED, _("Deleted only"));
        m_viewMenu->AppendSeparator();
        m_viewMenu->AppendCheckItem(ID_HIDE_DUPLICATES, _("Hide duplicates"));
        m_viewMenu->AppendCheckItem(ID_TOGGLE_SIDEBAR, _("Navigation panel") + "\tCtrl+B");
        m_viewMenu->AppendSeparator();
        m_viewMenu->Append(ID_SEARCH_BACK, _("Search back") + "\tAlt+Left");
        m_viewMenu->Append(ID_SEARCH_FORWARD, _("Search forward") + "\tAlt+Right");
        m_viewMenu->AppendSeparator();
        m_columns_menu = new wxMenu();
        const std::array<wxString, sort_column_count> col_names{
            _("Author"), _("Title"), _("Series"), _("Year"), _("Lang"),
            _("Size"),   _("Rating"), _("Format"), _("Genre"), _("Date"),
        };
        for (size_t i = 0; i < sort_column_count; ++i)
        {
            m_columns_menu->AppendCheckItem(ID_COL_TOGGLE_FIRST + static_cast<int>(i), col_names[i]);
        }
        m_columns_menu->AppendSeparator();
        m_columns_menu->Append(ID_RESET_COLUMNS, _("Reset columns"));
        m_viewMenu->AppendSubMenu(m_columns_menu, _("Columns"));
        menu_bar->Append(m_viewMenu, _("View"));

        // Help menu.
        m_helpMenu = new wxMenu();
        m_helpMenu->Append(ID_SEARCH_HELP, _("Search syntax and shortcuts...") + "\tF1");
        m_helpMenu->AppendSeparator();
        m_helpMenu->Append(wxID_ABOUT, _("About LitRealm..."));
        menu_bar->Append(m_helpMenu, _("Help"));

        SetMenuBar(menu_bar);
    }

    void MainFrame::build_layout()
    {
        auto* root = new wxBoxSizer(wxVERTICAL);

        // 1. Unified Variant A metallic/graphite toolbar.
        m_toolbar = new UnifiedToolbar(this,
                                       ID_TOGGLE_SIDEBAR,
                                       wxID_OPEN,
                                       wxID_SAVE,
                                       ID_OPEN_OUTPUT_FOLDER,
                                       wxID_PREFERENCES,
                                       ID_TOOLBAR_FILTER,
                                       ID_SEARCH_BACK,
                                       ID_SEARCH_FORWARD,
                                       ID_SEARCH_BOX);
        root->Add(m_toolbar, 0, wxEXPAND);

        // 2. Non-blocking save notification banner.
        m_banner = new TactileBanner(this);
        root->Add(m_banner, 0, wxEXPAND);

        // 3. Outer split view: collapsible FacetSidebar on left, [BookListCtrl | Inspector] on right.
        m_outerSplitter = new TactileSplitter(this);
        m_outerSplitter->SetMinimumPaneSize(FromDIP(180));
        m_outerSplitter->SetSashGravity(0.0);

        m_sidebar = new FacetSidebar(m_outerSplitter, ID_SIDEBAR_PANEL);
        m_sidebar->Hide();

        m_splitter = new TactileSplitter(m_outerSplitter);
        m_splitter->SetMinimumPaneSize(FromDIP(240));

        m_listPanel = new wxPanel(m_splitter, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
        m_list      = new BookListCtrl(m_listPanel);
        auto* list_sizer = new wxBoxSizer(wxVERTICAL);
        list_sizer->Add(m_list, 1, wxEXPAND);
        m_listPanel->SetSizer(list_sizer);

        m_detailsPanel = new wxPanel(m_splitter, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
        auto* details_sizer = new wxBoxSizer(wxVERTICAL);

        m_hero = new BookHeroPanel(m_detailsPanel);
        m_hero->SetId(ID_HERO_PANEL);
        m_hero->Hide();
        details_sizer->Add(m_hero, 0, wxEXPAND);

        m_heroDivider = new wxPanel(m_detailsPanel, wxID_ANY, wxDefaultPosition, wxSize(-1, 1), wxBORDER_NONE);
        m_heroDivider->SetMinSize(wxSize(-1, 1));
        m_heroDivider->Hide();
        details_sizer->Add(m_heroDivider, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(12));

        // Compact user-library action strip (favorite, reading status, shelves, personal rating, note).
        m_userBar = new wxPanel(m_detailsPanel, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
        auto* user_sizer = new wxBoxSizer(wxHORIZONTAL);

        m_favBtn = new TactileButton(m_userBar, ID_USER_FAV_BTN, wxString::FromUTF8("☆"), std::nullopt, false, false, false);
        m_favBtn->SetToolTip(_("Toggle favorite (Ctrl+D)"));

        wxArrayString status_choices;
        status_choices.Add(_("No status"));
        status_choices.Add(_("Want to read"));
        status_choices.Add(_("Reading"));
        status_choices.Add(_("Read"));
        m_statusChoice = new wxChoice(m_userBar, ID_USER_STATUS_CHOICE, wxDefaultPosition, wxDefaultSize, status_choices);
        m_statusChoice->SetToolTip(_("Reading status"));

        m_shelvesBtn = new TactileButton(m_userBar, ID_USER_SHELVES_BTN, _("Shelves..."), std::nullopt, false, false, false);
        m_shelvesBtn->SetToolTip(_("Assign personal shelves"));

        wxArrayString rating_choices;
        rating_choices.Add(wxString::FromUTF8("—"));
        for (int r = 0; r <= 5; ++r)
        {
            rating_choices.Add(wxString::Format(wxString::FromUTF8("%d ★"), r));
        }
        m_userRatingChoice = new wxChoice(m_userBar, ID_USER_RATING_CHOICE, wxDefaultPosition, wxDefaultSize, rating_choices);
        m_userRatingChoice->SetToolTip(_("Personal rating"));

        m_noteBtn = new TactileButton(m_userBar, ID_USER_NOTE_BTN, _("Note..."), std::nullopt, false, false, false);
        m_noteBtn->SetToolTip(_("Edit personal note"));

        user_sizer->Add(m_favBtn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
        user_sizer->Add(m_statusChoice, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
        user_sizer->Add(m_shelvesBtn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
        user_sizer->Add(m_userRatingChoice, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
        user_sizer->Add(m_noteBtn, 0, wxALIGN_CENTER_VERTICAL);
        auto* user_outer = new wxBoxSizer(wxVERTICAL);
        user_outer->Add(user_sizer, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP | wxBOTTOM, FromDIP(6));
        m_userBar->SetSizer(user_outer);
        m_userBar->Hide();
        details_sizer->Add(m_userBar, 0, wxEXPAND);

        m_details = new wxHtmlWindow(m_detailsPanel, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxHW_SCROLLBAR_AUTO | wxBORDER_NONE);
        m_details->SetBorders(12);
        m_details->SetCanFocus(false);
        details_sizer->Add(m_details, 1, wxEXPAND);

        // Pinned bottom inspector action bar.
        m_actionBar = new wxPanel(m_detailsPanel, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
        auto* act_sizer = new wxBoxSizer(wxHORIZONTAL);
        act_sizer->AddStretchSpacer(1);
        m_openBookBtn = new TactileButton(m_actionBar, ID_OPEN_BUTTON, _("Open"), icon_id::open_book, false, false, false);
        m_openBookBtn->SetToolTip(_("Open book in system reader (Ctrl+Enter)"));
        m_saveBtn = new TactileButton(m_actionBar, ID_SAVE_BUTTON, _("Save book"), icon_id::save_book, true, true, false);
        m_saveBtn->SetToolTip(_("Save in default format, or click the arrow to choose another format"));

        act_sizer->Add(m_openBookBtn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
        act_sizer->Add(m_saveBtn, 0, wxALIGN_CENTER_VERTICAL);
        auto* act_outer = new wxBoxSizer(wxVERTICAL);
        act_outer->Add(act_sizer, 0, wxEXPAND | wxALL, FromDIP(10));
        m_actionBar->SetSizer(act_outer);
        m_actionBar->Bind(wxEVT_SIZE, [this](wxSizeEvent& e)
        {
            fit_action_bar();
            e.Skip();
        });
        details_sizer->Add(m_actionBar, 0, wxEXPAND);

        m_detailsPanel->SetSizer(details_sizer);
        m_splitter->SplitVertically(m_listPanel, m_detailsPanel, FromDIP(680));

        m_outerSplitter->Initialize(m_splitter);
        m_outerSplitter->Bind(wxEVT_SPLITTER_SASH_POS_CHANGED, [this](wxSplitterEvent& ev)
        {
            if (m_sidebar_visible)
            {
                m_sidebar_width = std::clamp(ev.GetSashPosition(), FromDIP(180), FromDIP(500));
                auto* cfg       = wxConfigBase::Get();
                cfg->Write("view/sidebar_width", static_cast<long>(m_sidebar_width));
                cfg->Flush();
            }
            ev.Skip();
        });
        root->Add(m_outerSplitter, 1, wxEXPAND);

        // 4. Finder-style bottom status bar.
        m_statusBar = new TactileStatusBar(this, ID_STATUS_BAR);
        root->Add(m_statusBar, 0, wxEXPAND);

        SetSizer(root);
        Layout();
    }

    void MainFrame::apply_theme()
    {
        const bool is_dark = resolve_is_dark(m_theme_mode, detect_system_dark());
        m_palette          = make_theme_palette(is_dark);

        SetBackgroundColour(m_palette.inspector_bg);
        m_toolbar->apply_theme(m_palette);
        m_banner->apply_theme(m_palette);
        m_outerSplitter->apply_theme(m_palette);
        m_sidebar->apply_theme(m_palette);
        m_splitter->apply_theme(m_palette);
        m_listPanel->SetBackgroundColour(m_palette.list_bg);
        m_list->apply_theme(m_palette);
        m_detailsPanel->SetBackgroundColour(m_palette.inspector_bg);
        m_hero->apply_theme(m_palette);
        m_heroDivider->SetBackgroundColour(m_palette.inspector_divider);
        m_userBar->SetBackgroundColour(m_palette.inspector_bg);
        m_favBtn->apply_theme(m_palette);
        m_shelvesBtn->apply_theme(m_palette);
        m_noteBtn->apply_theme(m_palette);
        m_actionBar->SetBackgroundColour(m_palette.inspector_bg);
        m_openBookBtn->apply_theme(m_palette);
        m_saveBtn->apply_theme(m_palette);
        m_statusBar->apply_theme(m_palette);

        const wxPoint scroll = m_details->GetViewStart();
        render_details_html();
        m_details->Scroll(scroll);
        Refresh(false);
    }

    void MainFrame::open_library(const std::filesystem::path& path)
    {
        request_library(path);
    }

    void MainFrame::open_last_library()
    {
        wxString last_path;
        wxConfigBase::Get()->Read("library/inpx_path", &last_path);

        if (last_path.empty())
        {
            return;
        }

        const auto      path = to_fs_path(last_path);
        std::error_code ec;

        if (std::filesystem::exists(path, ec))
        {
            request_library(path);
        }
    }

    void MainFrame::sync_filter_ui()
    {
        if (auto* item = m_viewMenu->FindItem(ID_FILTER_ACTIVE))
        {
            item->Check(m_filter == book_filter_mode::active);
        }
        if (auto* item = m_viewMenu->FindItem(ID_FILTER_ALL))
        {
            item->Check(m_filter == book_filter_mode::all);
        }
        if (auto* item = m_viewMenu->FindItem(ID_FILTER_DELETED))
        {
            item->Check(m_filter == book_filter_mode::deleted);
        }
        if (auto* item = m_viewMenu->FindItem(ID_HIDE_DUPLICATES))
        {
            item->Check(m_hide_duplicates);
        }
        if (auto* item = m_viewMenu->FindItem(ID_TOGGLE_SIDEBAR))
        {
            item->Check(m_sidebar_visible);
        }
        if (m_toolbar && m_toolbar->filter())
        {
            m_toolbar->filter()->set_mode(m_filter);
        }
    }

    void MainFrame::save_view_settings()
    {
        wxConfigBase* config = wxConfigBase::Get();
        config->Write("view/book_filter", from_utf8(book_filter_mode_key(m_filter)));
        config->Write("view/hide_duplicates", m_hide_duplicates);
        config->Write("view/sort_column", static_cast<long>(m_sort_spec.column));
        config->Write("view/sort_ascending", static_cast<long>(m_sort_spec.ascending));
        config->Flush();
    }

    void MainFrame::set_placeholder()
    {
        m_selected_book = nullptr;
        m_cover_timer.Stop();
        m_toolbar->search_box()->ChangeValue(wxEmptyString);
        SetTitle("LitRealm");

        if (m_cover_service)
        {
            m_cover_service->cancel();
        }

        m_hero->clear();
        m_hero->Hide();
        m_heroDivider->Hide();
        m_userBar->Hide();
        m_detailsPanel->Layout();

        m_list->SetBooks({});
        m_list->Enable(false);
        m_toolbar->search_box()->Enable(false);

        set_result_summary(_("Open a library to start"));
        set_status_message(wxEmptyString);
        set_right_status(_("No library loaded"));

        set_details_html("<h2>" + html_escape(_("LitRealm")) + "</h2><p>"
                         + html_escape(_("Open an INPX library to browse, search, and convert books.")) + "</p>");

        update_action_states();
    }

    void MainFrame::on_open_library(wxCommandEvent&)
    {
        if (m_loading)
        {
            return;
        }

        wxConfigBase* config = wxConfigBase::Get();
        wxString      last_path;
        config->Read("library/inpx_path", &last_path);

        wxFileDialog dialog{this,
                            _("Open INPX library"),
                            last_path.empty() ? wxString{} : wxFileName{last_path}.GetPath(),
                            wxEmptyString,
                            // TRANSLATORS: Keep the file patterns (*.inpx, *.*) unchanged; translate only the
                            // descriptions before each '|'.
                            _("INPX files (*.inpx)|*.inpx|All files (*.*)|*.*"),
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST};

        if (dialog.ShowModal() == wxID_OK)
        {
            load_library(to_fs_path(dialog.GetPath()));
        }
    }

    void MainFrame::load_library(const std::filesystem::path& path)
    {
        if (m_loading || m_load_thread.joinable())
        {
            return;
        }

        std::error_code ec;
        if (!std::filesystem::exists(path, ec))
        {
            wxMessageBox(_("The selected INPX file does not exist."), _("Open library"), wxOK | wxICON_ERROR, this);
            return;
        }

        m_loading = true;
        m_search_timer.Stop();
        m_search_service->cancel();
        clear_details();
        m_load_progress.cancel.store(false, std::memory_order_relaxed);
        m_load_progress.files_done.store(0);
        m_load_progress.books.store(0);
        m_load_progress.files_total.store(0);

        m_toolbar->search_box()->Enable(false);
        m_list->Enable(false);
        update_action_states();

        set_result_summary(_("Loading library..."));
        set_status_message(wxEmptyString);
        set_right_status(to_wx_string(path.filename()));
        m_load_timer.Start(100);

        auto absolute_path = std::filesystem::absolute(path, ec);

        try
        {
            const sort_spec              load_sort       = m_sort_spec;
            const litrealm::books_filter load_filter     = current_books_filter();
            const bool                   load_hide_dups  = m_hide_duplicates;
            const auto                   genre_labels    = m_genre_labels;
            const auto                   user_store_copy = m_user_store;
            const uint64_t               next_user_epoch = ++m_user_view_epoch;
            const auto                   final_path      = ec ? path : std::move(absolute_path);
            const auto                   cache_path      = litrealm::index_cache_path(final_path, app_paths_current().cache_dir);
            m_load_thread = std::jthread([this, path = final_path, cache_path, load_sort, load_filter, load_hide_dups, genre_labels, user_store_copy, next_user_epoch]
            {
                auto result             = std::make_shared<load_result>();
                result->path            = path;
                result->cache_path      = cache_path;
                result->sort            = load_sort;
                result->filter          = load_filter;
                result->hide_duplicates = load_hide_dups;

                try
                {
                    std::expected<litrealm::book_collection, std::string> loaded = std::unexpected{"cache miss"};

                    try
                    {
                        loaded = litrealm::load_index_cache(path, cache_path, &m_load_progress.cancel);
                    }
                    catch (const std::exception& e)
                    {
                        std::println("Index cache read threw: {}", e.what());
                        loaded = std::unexpected{e.what()};
                    }
                    catch (...)
                    {
                        loaded = std::unexpected{"unknown cache error"};
                    }

                    if (loaded)
                    {
                        result->from_cache = true;
                        std::println("Loaded index cache: {}", litrealm::path_to_utf8(cache_path));
                    }
                    else if (m_load_progress.cancel.load(std::memory_order_relaxed))
                    {
                        result->error = litrealm::load_cancelled;
                    }
                    else
                    {
                        litrealm::inpx_loader loader;
                        loaded = loader.load(path, &m_load_progress);
                    }

                    if (!result->error.empty())
                    {
                        // Cancelled during cache read.
                    }
                    else if (!loaded)
                    {
                        result->error = loaded.error();
                    }
                    else
                    {
                        result->collection     = std::make_shared<litrealm::book_collection>(std::move(*loaded));
                        result->collection_key = litrealm::user_library_store::make_collection_key(
                            result->collection->collection_name,
                            result->path);
                        result->user_view = user_store_copy.build_view(
                            result->collection_key,
                            *result->collection,
                            next_user_epoch,
                            &m_load_progress.cancel,
                            &result->remapped_libids);

                        std::vector<const litrealm::book_item*> initial_books;
                        initial_books.reserve(result->collection->data.size());
                        for (const auto& [id, book] : result->collection->data)
                        {
                            if (load_filter == litrealm::books_filter::active && book.is_deleted) continue;
                            if (load_filter == litrealm::books_filter::deleted && !book.is_deleted) continue;
                            initial_books.push_back(&book);
                        }
                        if (load_hide_dups)
                        {
                            auto grouped              = group_duplicates(initial_books, &m_load_progress.cancel);
                            initial_books             = std::move(grouped.canonical_books);
                            result->hidden_duplicates = grouped.hidden_count;
                            if (!grouped.edition_groups.empty())
                            {
                                result->edition_groups = std::make_shared<edition_group_map>(std::move(grouped.edition_groups));
                            }
                        }
                        sort_books(initial_books, load_sort, &m_load_progress.cancel, genre_labels.get());
                        result->catalog = std::move(initial_books);

                        if (m_load_progress.cancel.load(std::memory_order_relaxed))
                        {
                            result->collection.reset();
                            result->catalog.clear();
                            result->error = litrealm::load_cancelled;
                        }
                    }
                }
                catch (const std::exception& e)
                {
                    result->error = e.what();
                }
                catch (...)
                {
                    result->error = "unknown library load error";
                }

                auto* event = new wxThreadEvent{EVT_LIBRARY_LOADED};
                event->SetPayload(result);
                wxQueueEvent(this, event);
            });
        }
        catch (const std::exception& e)
        {
            std::println("Can not start the library load thread: {}", e.what());
            m_loading = false;
            m_load_timer.Stop();

            if (m_library)
            {
                m_toolbar->search_box()->Enable(true);
                m_list->Enable(true);
                set_status_message(_("Library loaded"));
                update_library_status();
                apply_filter();
            }
            else
            {
                set_placeholder();
            }

            update_action_states();
            wxMessageBox(from_utf8(e.what()), _("Library load failed"), wxOK | wxICON_ERROR, this);
        }
    }

    void MainFrame::request_library(const std::filesystem::path& path)
    {
        if (m_loading || m_load_thread.joinable())
        {
            m_pending_library_path = path;
            m_load_progress.cancel.store(true, std::memory_order_relaxed);
            return;
        }

        if (path.empty())
        {
            clear_library();
        }
        else
        {
            load_library(path);
        }
    }

    void MainFrame::apply_pending_library()
    {
        if (!m_pending_library_path)
        {
            return;
        }

        const auto path = std::move(*m_pending_library_path);
        m_pending_library_path.reset();

        if (path.empty())
        {
            clear_library();
        }
        else
        {
            load_library(path);
        }
    }

    void MainFrame::clear_library()
    {
        m_search_timer.Stop();
        m_search_service->cancel();
        if (m_facet_index)
        {
            m_facet_index->cancel();
        }
        if (m_opds_server)
        {
            m_opds_server->clear_library();
        }
        if (m_sidebar)
        {
            m_sidebar->clear();
        }
        ++m_library_epoch;
        m_cache_write_cancel.store(true, std::memory_order_relaxed);
        if (m_cover_service)
        {
            m_cover_service->clear_cache();
        }
        m_hero->clear_cover_cache();

        m_list->SetBooks({});
        m_library.reset();
        m_collection_key.clear();
        m_user_view.reset();
        m_edition_groups.reset();
        m_hidden_duplicates          = 0;
        m_selected_canonical_book    = nullptr;
        m_inspected_edition_override = nullptr;
        m_catalog.clear();
        m_current_query.clear();
        m_current_query_allow_short = false;
        clear_search_history();
        set_placeholder();

        wxConfigBase* config = wxConfigBase::Get();
        config->Write("library/inpx_path", wxString{});
        config->Flush();
    }

    void MainFrame::set_result_summary(const wxString& text)
    {
        m_result_summary = text;
        update_status_left();
    }

    void MainFrame::set_status_message(const wxString& text)
    {
        m_status_message = text;
        update_status_left();
    }

    void MainFrame::set_right_status(const wxString& text)
    {
        m_statusBar->set_right_text(text);
    }

    void MainFrame::update_status_left()
    {
        if (!m_library || m_loading)
        {
            wxString left = m_result_summary;
            if (!m_status_message.empty())
            {
                if (!left.empty()) left += " | ";
                left += m_status_message;
            }
            m_statusBar->set_left_text(left);
            return;
        }

        wxString left = m_result_summary;
        const size_t sel = m_list ? m_list->GetSelectedCount() : 0;
        if (sel > 1)
        {
            if (!left.empty()) left += wxString::FromUTF8(" \xC2\xB7 ");
            left += wxString::Format(_("Selected: %s"), format_count(sel));
        }
        if (!m_status_message.empty())
        {
            if (!left.empty()) left += " | ";
            left += m_status_message;
        }
        m_statusBar->set_left_text(left);
    }

    void MainFrame::update_library_status()
    {
        update_status_left();

        if (!m_library)
        {
            return;
        }

        wxString status = _("Library");
        if (!m_library->collection_name.empty())
        {
            status = from_utf8(m_library->collection_name);
        }

        if (!m_library->version.empty())
        {
            status += " " + from_utf8(m_library->version);
        }

        if (!m_library->failed_items.empty())
        {
            const auto skipped = m_library->failed_items.size();
            status += " | "
                      + wxString::Format(wxPLURAL("%s item skipped", "%s items skipped", static_cast<int>(skipped)),
                                         format_count(skipped));
        }

        set_right_status(status);
    }

    void MainFrame::on_load_timer(wxTimerEvent&)
    {
        if (!m_loading)
        {
            m_load_timer.Stop();
            return;
        }

        const size_t done  = m_load_progress.files_done.load();
        const size_t total = m_load_progress.files_total.load();
        const size_t books = m_load_progress.books.load();

        if (total > 0 && done >= total)
        {
            set_result_summary(_("Preparing catalog..."));
        }
        else
        {
            set_result_summary(wxString::Format(wxPLURAL("Loading %s/%s, %s book", "Loading %s/%s, %s books", static_cast<int>(books)),
                                                format_count(done),
                                                format_count(total),
                                                format_count(books)));
        }
    }

    void MainFrame::on_library_loaded(wxThreadEvent& event)
    {
        m_load_timer.Stop();
        m_loading = false;

        if (m_load_thread.joinable())
        {
            m_load_thread.join();
        }

        const auto result = event.GetPayload<std::shared_ptr<load_result>>();

        if (!result)
        {
            update_action_states();
            apply_pending_library();
            return;
        }

        if (!result->error.empty())
        {
            if (result->error == litrealm::load_cancelled && m_pending_library_path)
            {
                update_action_states();
                apply_pending_library();
                return;
            }

            std::println("Library load failed: {}", result->error);
            wxMessageBox(from_utf8(result->error), _("Library load failed"), wxOK | wxICON_ERROR, this);
            set_status_message(_("Library load failed"));

            if (m_library)
            {
                m_toolbar->search_box()->Enable(true);
                m_list->Enable(true);
                update_library_status();
                apply_filter();
            }
            else
            {
                set_placeholder();
            }

            update_action_states();
            apply_pending_library();
            return;
        }

        m_search_timer.Stop();
        clear_details();
        m_search_service->cancel();
        if (m_cover_service)
        {
            m_cover_service->clear_cache();
        }
        m_hero->clear_cover_cache();
        m_list->SetBooks({});

        m_library           = result->collection;
        ++m_library_epoch;
        m_collection_key    = std::move(result->collection_key);
        m_user_view         = std::move(result->user_view);
        if (!result->remapped_libids.empty())
        {
            m_user_store.remap_entry_libids(m_collection_key, result->remapped_libids);
        }
        m_edition_groups    = std::move(result->edition_groups);
        m_hidden_duplicates = result->hidden_duplicates;
        m_catalog           = std::move(result->catalog);

        std::println("Loaded {} books", m_library->data.size());

        m_toolbar->search_box()->ChangeValue(wxEmptyString);
        m_current_query.clear();
        m_current_query_allow_short = false;
        clear_search_history();
        m_toolbar->search_box()->Enable(true);
        m_list->Enable(true);

        set_status_message(_("Library loaded"));
        update_library_status();

        wxString title = "LitRealm";
        if (!m_library->collection_name.empty())
        {
            title += " - " + from_utf8(m_library->collection_name);
        }
        SetTitle(title);

        wxConfigBase::Get()->Write("library/inpx_path", to_wx_string(result->path));
        wxConfigBase::Get()->Flush();
        add_recent_library(result->path);

        if (!result->from_cache && m_library && !result->cache_path.empty())
        {
            m_cache_write_cancel.store(true, std::memory_order_relaxed);
            if (m_cache_write_thread.joinable())
            {
                m_cache_write_thread.join();
            }

            m_cache_write_cancel.store(false, std::memory_order_relaxed);
            std::shared_ptr<const litrealm::book_collection> const_lib = m_library;
            const auto                                       cp        = result->cache_path;

            m_cache_write_thread = std::jthread([this, const_lib = std::move(const_lib), cp]
            {
                if (const auto saved = litrealm::save_index_cache(*const_lib, cp, &m_cache_write_cancel); !saved)
                {
                    std::println("Index cache save skipped/failed: {}", saved.error());
                }
            });
        }

        const size_t total = m_library->data.size();
        const size_t shown = m_catalog.size();
        set_book_list(m_catalog);
        wxString summary = wxString::Format(_("Shown %s of %s"), format_count(shown), format_count(total));
        if (m_hidden_duplicates > 0)
        {
            summary += wxString::Format(_(" (%s duplicates hidden)"), format_count(m_hidden_duplicates));
        }
        else if (m_filter == book_filter_mode::active && total > shown)
        {
            summary += wxString::Format(_(" (%s hidden as deleted)"), format_count(total - shown));
        }
        set_result_summary(summary);
        refresh_sidebar_facets();
        if (result->filter != current_books_filter()
            || result->hide_duplicates != m_hide_duplicates
            || result->sort.column != m_sort_spec.column
            || result->sort.ascending != m_sort_spec.ascending)
        {
            apply_filter();
        }
        if (m_opds_server && m_opds_server->is_running())
        {
            m_opds_server->set_user_library(m_user_view);
            m_opds_server->set_library_async(m_library, m_genre_labels);
        }
        update_action_states();
        m_toolbar->search_box()->SetFocus();
        apply_pending_library();
    }

    void MainFrame::on_search_text(wxCommandEvent&)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        m_current_query_allow_short = false;
        m_search_timer.StartOnce(200);
    }

    void MainFrame::on_search_enter(wxCommandEvent&)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        m_search_timer.Stop();
        m_current_query_allow_short = true;
        start_search();
    }

    void MainFrame::on_search_cancel(wxCommandEvent&)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        m_search_timer.Stop();
        m_search_service->cancel();
        m_toolbar->search_box()->ChangeValue(wxEmptyString);
        m_current_query.clear();
        m_current_query_allow_short = false;
        apply_filter();
    }

    void MainFrame::on_search_timer(wxTimerEvent&)
    {
        m_current_query_allow_short = false;
        start_search();
    }

    void MainFrame::show_short_query_hint()
    {
        clear_details();
        m_list->SetBooks({});
        set_result_summary(_("Type 3+ characters or press Enter to search short words"));
        set_status_message(wxEmptyString);
        set_details_html("<p>" + html_escape(_("Type at least 3 characters in each word, or press Enter to run a word-boundary search for 1-2 character terms.")) + "</p>");
        update_action_states();
    }

    void MainFrame::start_search()
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const std::string            query  = m_toolbar->search_box()->GetValue().ToStdString(wxConvUTF8);
        const litrealm::search_query parsed = litrealm::parse_search_query(query);

        m_search_service->cancel();

        if (!parsed.has_any_non_space)
        {
            m_current_query.clear();
            m_current_query_allow_short = false;
            apply_filter();
            return;
        }

        if (!parsed.is_runnable(m_current_query_allow_short))
        {
            m_current_query = query;
            show_short_query_hint();
            return;
        }

        m_current_query = query;
        if (!m_navigating_history)
        {
            record_search_history(query, m_current_query_allow_short);
            record_recent_search(query);
        }
        set_result_summary(_("Searching..."));
        set_status_message(wxEmptyString);

        m_search_service->search(m_library,
                                 query,
                                 {.filter             = current_books_filter(),
                                  .allow_short_tokens = m_current_query_allow_short,
                                  .user_data          = m_user_view},
                                 m_sort_spec,
                                 m_genre_labels,
                                 m_hide_duplicates);
    }

    void MainFrame::on_search_results(wxThreadEvent& event)
    {
        const auto result = event.GetPayload<std::shared_ptr<search_result>>();

        if (m_loading || !result || result->generation != m_search_service->generation())
        {
            return;
        }

        if (!result->error.empty())
        {
            std::println("Search \"{}\" failed: {}", result->query, result->error);
            set_result_summary(_("Search failed") + ": " + from_utf8(result->error));
            set_status_message(wxEmptyString);
            m_edition_groups.reset();
            m_hidden_duplicates = 0;
            set_book_list({});
            return;
        }

        m_edition_groups    = result->edition_groups;
        m_hidden_duplicates = result->hidden_duplicates;

        if (result->catalog_sort)
        {
            const size_t shown  = result->books.size();
            const size_t total  = result->total_catalog_count;
            m_catalog           = std::move(result->books);
            set_book_list(m_catalog);

            wxString summary = wxString::Format(_("Shown %s of %s"), format_count(shown), format_count(total));
            if (m_hidden_duplicates > 0)
            {
                summary += wxString::Format(_(" (%s duplicates hidden)"), format_count(m_hidden_duplicates));
            }
            else if (m_filter == book_filter_mode::active && total > shown)
            {
                summary += wxString::Format(_(" (%s hidden as deleted)"), format_count(total - shown));
            }
            set_result_summary(summary);
            set_status_message(wxString::Format(_("Updated in %.0f ms"), result->elapsed_ms));
            return;
        }

        const size_t count = result->books.size();
        std::println("Search \"{}\": {} matches, {:.0f} ms", result->query, count, result->elapsed_ms);

        set_book_list(std::move(result->books));

        if (count == 0)
        {
            set_result_summary(_("No books found"));
            set_details_html("<p>" + html_escape(_("No books match the query.")) + "</p>");
        }
        else
        {
            wxString summary = wxString::Format(wxPLURAL("Found %s book", "Found %s books", static_cast<int>(count)),
                                                format_count(count));
            if (m_hidden_duplicates > 0)
            {
                summary += wxString::Format(_(" (%s duplicates hidden)"), format_count(m_hidden_duplicates));
            }
            set_result_summary(summary);
        }

        set_status_message(wxString::Format(_("Search finished in %.0f ms"), result->elapsed_ms));
    }

    litrealm::books_filter MainFrame::current_books_filter() const noexcept
    {
        switch (m_filter)
        {
        case book_filter_mode::all:     return litrealm::books_filter::all;
        case book_filter_mode::deleted: return litrealm::books_filter::deleted;
        case book_filter_mode::active:  return litrealm::books_filter::active;
        }
        return litrealm::books_filter::active;
    }

    void MainFrame::apply_filter()
    {
        if (m_loading || !m_library)
        {
            return;
        }

        if (!m_current_query.empty())
        {
            start_search();
            return;
        }

        set_status_message(_("Updating catalog..."));
        m_search_service->filter_and_sort_catalog(
            m_library,
            current_books_filter(),
            m_sort_spec,
            m_hide_duplicates,
            m_genre_labels);
    }

    void MainFrame::set_book_list(std::vector<const litrealm::book_item*> books)
    {
        long selected = 0;

        if (!books.empty())
        {
            const auto*  config = wxConfigBase::Get();
            wxString     saved_path;
            wxLongLong_t saved_id{};

            if (config->Read("library/selected_book_path", &saved_path) && same_library(saved_path, m_library->inpx_path)
                && config->Read("library/selected_book_id", &saved_id))
            {
                const auto saved = std::ranges::find(books, saved_id, &litrealm::book_item::unique_id);
                if (saved != books.end())
                {
                    selected = static_cast<long>(saved - books.begin());
                }
            }
        }

        wxEventBlocker block_selection(m_list, wxEVT_LIST_ITEM_SELECTED);
        wxEventBlocker block_deselection(m_list, wxEVT_LIST_ITEM_DESELECTED);

        m_list->ClearSelection();
        m_list->SetBooks(std::move(books));

        if (const auto* book = m_list->GetBook(selected))
        {
            m_selected_canonical_book    = book;
            m_inspected_edition_override = nullptr;
            m_list->Select(selected);
            m_list->Focus(selected);
            m_list->EnsureVisible(selected);
            update_details(*book);
        }
        else
        {
            clear_details();
        }

        update_action_states();
        update_status_left();
    }

    void MainFrame::set_details_html(wxString html)
    {
        m_details_html = std::move(html);
        m_details_annotation.clear();
        render_details_html();
    }

    void MainFrame::render_details_html()
    {
        const wxString background = m_palette.inspector_bg.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString text       = m_palette.inspector_text.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString link       = m_palette.inspector_link.GetAsString(wxC2S_HTML_SYNTAX);
        const wxString muted      = m_palette.inspector_muted.GetAsString(wxC2S_HTML_SYNTAX);

        wxString details_body = m_details_html;
        // Resolve the muted color token on each render so live theme switches update metadata labels.
        details_body.Replace("color=\"__LITREALM_MUTED__\"", "color=\"" + muted + "\"");

        // Annotation is rendered FIRST so it is immediately visible above technical file metadata.
        m_details->SetPage("<html><body bgcolor=\"" + background + "\" text=\"" + text + "\" link=\"" + link + "\">"
                           + m_details_annotation + details_body + "</body></html>");
    }

    void MainFrame::on_system_colour_changed(wxSysColourChangedEvent& event)
    {
        // Always re-apply theme via CallAfter so child propagation (wxListMainWindow::OnSysColourChanged)
        // never clobbers BookListCtrl colors in System, Classic Light, or Classic Dark modes.
        CallAfter([this] { apply_theme(); });
        event.Skip();
    }

    void MainFrame::clear_details()
    {
        m_selected_book              = nullptr;
        m_selected_canonical_book    = nullptr;
        m_inspected_edition_override = nullptr;
        m_cover_timer.Stop();

        if (m_cover_service)
        {
            m_cover_service->cancel();
        }

        m_hero->clear();
        m_hero->Hide();
        m_heroDivider->Hide();
        m_userBar->Hide();
        m_detailsPanel->Layout();

        set_details_html("<p>" + html_escape(_("Select a book to see its details.")) + "</p>");
        update_action_states();
    }

    void MainFrame::update_details(const litrealm::book_item& book)
    {
        m_selected_book = &book;
        m_cover_timer.Stop();

        if (m_cover_service)
        {
            m_cover_service->cancel();
        }

        const auto hero_state = m_hero->set_book(book);
        m_hero->Show();
        m_heroDivider->Show();
        sync_user_bar(&book);
        m_userBar->Show();

        // Build bottom technical details & keywords (Annotation will appear above this block).
        // Use a sentinel color attribute resolved in render_details_html() so live theme switches recolor labels.
        const wxString mut = "__LITREALM_MUTED__";
        wxString       html;

        if (const auto* uentry = m_user_view ? m_user_view->find(book.unique_id) : nullptr; uentry && !uentry->is_empty())
        {
            wxString uline;
            if (uentry->favorite)
            {
                uline += wxString::FromUTF8("<b>★ ") + html_escape(_("Favorite")) + "</b>";
            }
            if (uentry->status != litrealm::reading_status::none)
            {
                if (!uline.empty()) uline += wxString::FromUTF8(" · ");
                wxString st;
                switch (uentry->status)
                {
                case litrealm::reading_status::want:    st = _("Want to read"); break;
                case litrealm::reading_status::reading: st = _("Reading"); break;
                case litrealm::reading_status::read:    st = _("Read"); break;
                case litrealm::reading_status::none:    break;
                }
                uline += html_escape(st);
            }
            if (uentry->user_rating >= 0)
            {
                if (!uline.empty()) uline += wxString::FromUTF8(" · ");
                uline += wxString::Format(wxString::FromUTF8("%s: %d/5"), html_escape(_("My rating")), static_cast<int>(uentry->user_rating));
            }
            if (!uentry->shelves.empty())
            {
                if (!uline.empty()) uline += wxString::FromUTF8(" · ");
                uline += "<font color=\"" + mut + "\">" + html_escape(_("Shelves")) + ":</font> ";
                for (size_t i = 0; i < uentry->shelves.size(); ++i)
                {
                    if (i > 0) uline += ", ";
                    uline += "<a href=\"litrealm://shelf/" + url_encode_utf8(uentry->shelves[i]) + "\">"
                             + html_escape(from_utf8(uentry->shelves[i])) + "</a>";
                }
            }
            if (!uline.empty())
            {
                html += "<p><font size=\"-1\">" + uline + "</font></p>";
            }
            if (!uentry->note.empty())
            {
                wxString note_html = html_escape(from_utf8(uentry->note));
                note_html.Replace("\r\n", "<br>");
                note_html.Replace("\n", "<br>");
                html += "<p><font size=\"-1\" color=\"" + mut + "\"><b>" + html_escape(_("Personal note"))
                        + ":</b></font><br><font size=\"-1\">" + note_html + "</font></p>";
            }
        }

        // Keywords: split on ',' / ';', linkify only runnable queries (>=3 codepoints).
        const auto keywords = split_keywords(book.keywords);
        if (!keywords.empty())
        {
            html += "<p><font size=\"-1\" color=\"" + mut + "\"><b>" + html_escape(_("Keywords")) + ":</b></font> ";
            for (size_t i = 0; i < keywords.size(); ++i)
            {
                if (i > 0)
                {
                    html += ", ";
                }
                const std::string quoted = litrealm::quote_query_value(keywords[i]);
                if (litrealm::parse_search_query(quoted).is_runnable())
                {
                    html += "<a href=\"litrealm://keyword/" + url_encode_utf8(keywords[i]) + "\">"
                            + html_escape(from_utf8(keywords[i])) + "</a>";
                }
                else
                {
                    html += html_escape(from_utf8(keywords[i]));
                }
            }
            html += "</p>";
        }

        html += "<table cellpadding=\"2\" cellspacing=\"0\">";
        auto add_row_raw = [&html, &mut](const wxString& label, const wxString& raw_html)
        {
            if (raw_html.empty()) return;
            html += "<tr><td valign=\"top\" nowrap><font size=\"-1\" color=\"" + mut + "\"><b>"
                    + html_escape(label) + "</b></font></td><td><font size=\"-1\">"
                    + raw_html + "</font></td></tr>";
        };
        auto add_row = [&add_row_raw](const wxString& label, const wxString& value)
        {
            if (value.empty()) return;
            add_row_raw(label, html_escape(value));
        };

        if (hero_state.authors_truncated)
        {
            wxString all_authors;
            for (size_t i = 0; i < book.authors.size(); ++i)
            {
                if (i > 0) all_authors += ", ";
                const std::string full = book.authors[i].full_name();
                all_authors += "<a href=\"litrealm://author/" + url_encode_utf8(full) + "\">"
                               + html_escape(from_utf8(full)) + "</a>";
            }
            add_row_raw(_("Authors"), all_authors);
        }

        if (hero_state.genres_truncated)
        {
            wxString all_genres;
            for (size_t i = 0; i < book.genres.size(); ++i)
            {
                if (i > 0) all_genres += ", ";
                all_genres += "<a href=\"litrealm://genre/" + url_encode_utf8(book.genres[i]) + "\">"
                              + html_escape(genre_display_label(book.genres[i])) + "</a>";
            }
            add_row_raw(_("Genres"), all_genres);
        }

        add_row(_("Date"), format_date(book));

        wxString file = from_utf8(book.file.name);
        if (!file.empty())
        {
            wxString ext = from_utf8(book.file.ext);
            while (ext.StartsWith(".")) ext = ext.Mid(1);
            if (!ext.empty())
            {
                if (!file.EndsWith(".")) file += ".";
                file += ext;
            }
        }
        add_row(_("File"), file);

        if (m_library && book.source < m_library->source_archives.size())
        {
            add_row(_("Archive"), to_wx_string(m_library->source_archives[book.source].filename()));
        }

        add_row(_("LibID"), wxString::Format("%u", book.unique_id));

        if (m_library && !m_library->collection_name.empty())
        {
            wxString collection = from_utf8(m_library->collection_name);
            if (!m_library->version.empty())
            {
                collection += " " + from_utf8(m_library->version);
            }
            add_row(_("Collection"), collection);
        }

        html += "</table>";

        if (m_edition_groups)
        {
            const auto group_key = m_selected_canonical_book ? m_selected_canonical_book->unique_id : book.unique_id;
            if (const auto git = m_edition_groups->find(group_key); git != m_edition_groups->end() && git->second.size() > 1)
            {
                const auto& editions = git->second;
                html += "<p><font size=\"-1\" color=\"" + mut + "\"><b>"
                        + html_escape(wxString::Format(_("Other editions (%zu)"), editions.size() - 1))
                        + ":</b></font><br>";
                for (const auto* ed : editions)
                {
                    wxString ext = from_utf8(ed->file.ext);
                    while (ext.StartsWith(".")) ext = ext.Mid(1);
                    ext.MakeUpper();
                    if (ext.empty()) ext = "FB2";

                    wxString label = ext + ", " + format_size(ed->file.size);
                    if (const wxString yr = format_year(*ed); !yr.empty())
                    {
                        label += ", " + yr;
                    }
                    if (ed->rate >= 0)
                    {
                        label += wxString::Format(", %d/5", static_cast<int>(ed->rate));
                    }
                    label += wxString::Format(" (#%u)", ed->unique_id);

                    if (ed->unique_id == book.unique_id)
                    {
                        html += "<font size=\"-1\"><b>" + html_escape(label) + "</b> (" + html_escape(_("viewing")) + ")</font><br>";
                    }
                    else
                    {
                        html += wxString::Format("<font size=\"-1\"><a href=\"litrealm://edition/%u\">%s</a></font><br>",
                                                 ed->unique_id,
                                                 html_escape(label));
                    }
                }
                html += "</p>";
            }
        }

        m_details_html = std::move(html);
        m_details_annotation.clear();

        // Check LRU cache synchronously to avoid the 150ms cover/annotation blink on revisited books.
        if (const auto cached = m_cover_service ? m_cover_service->try_get_cached(book.unique_id) : std::nullopt)
        {
            if (!cached->annotation_html.empty())
            {
                m_details_annotation = "<h4>" + html_escape(_("Annotation")) + "</h4>"
                                       + from_utf8(cached->annotation_html) + "<hr>";
            }
            if (cached->error.empty() && !cached->bytes.empty())
            {
                m_hero->set_cover(book.unique_id, cached->bytes);
            }
            else
            {
                m_hero->clear_cover();
            }
        }
        else
        {
            m_hero->clear_cover();
            m_cover_timer.StartOnce(150);
        }

        render_details_html();
        m_details->Scroll(0, 0);
        m_detailsPanel->Layout();
        update_action_states();
    }

    void MainFrame::request_cover()
    {
        if (m_library && m_selected_book)
        {
            m_cover_service->request(m_library, *m_selected_book);
        }
    }

    void MainFrame::on_list_selected(wxListEvent& event)
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const long  index = event.GetIndex() >= 0 ? event.GetIndex() : m_list->GetSelectedBookIndex();
        const auto* book  = m_list->GetBook(index);

        if (!book)
        {
            clear_details();
        }
        else if (book != m_selected_canonical_book || m_inspected_edition_override != nullptr)
        {
            m_selected_canonical_book    = book;
            m_inspected_edition_override = nullptr;
            remember_book(*book);
            update_details(*book);
        }

        update_action_states();
        update_status_left();
    }

    void MainFrame::on_list_deselected(wxListEvent&)
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const size_t count = m_list->GetSelectedCount();

        if (count == 0)
        {
            clear_details();
        }
        else
        {
            const long  focused = m_list->GetFocusedItem();
            const long  index   = (focused >= 0 && m_list->IsSelected(focused)) ? focused : m_list->GetSelectedBookIndex();
            const auto* book    = m_list->GetBook(index);

            if (book && (book != m_selected_canonical_book || m_inspected_edition_override != nullptr))
            {
                m_selected_canonical_book    = book;
                m_inspected_edition_override = nullptr;
                update_details(*book);
            }
        }

        update_action_states();
        update_status_left();
    }

    void MainFrame::update_action_states()
    {
        const size_t count       = m_list ? m_list->GetSelectedCount() : 0;
        const bool   has_book    = (m_library != nullptr && !m_loading && (count > 0 || m_selected_book != nullptr));
        const bool   can_open    = has_book && count <= 1 && m_selected_book != nullptr;
        const auto   fmt         = configured_export_format();
        const auto   short_fmt   = short_export_format_label(fmt);
        const bool   can_back    = !m_loading && m_library && m_search_history_index > 1;
        const bool   can_forward = !m_loading && m_library && m_search_history_index < m_search_history.size();

        m_toolbar->set_open_enabled(!m_loading);
        m_toolbar->set_save_enabled(has_book);
        m_toolbar->set_history_enabled(can_back, can_forward);

        if (auto* item = m_fileMenu->FindItem(wxID_OPEN))
        {
            item->Enable(!m_loading);
        }
        if (auto* item = m_fileMenu->FindItem(ID_OPEN_BOOK))
        {
            item->Enable(can_open);
        }
        if (auto* item = m_fileMenu->FindItem(wxID_SAVE))
        {
            item->Enable(has_book);
            const wxString menu_lbl =
                count > 1
                    ? wxString::Format(wxPLURAL("Save %s book", "Save %s books", static_cast<int>(count)), format_count(count))
                    : _("Save book");
            item->SetItemLabel(menu_lbl + "\tCtrl+S");
        }
        if (auto* item = m_fileMenu->FindItem(ID_SAVE_TO_FOLDER))
        {
            item->Enable(has_book);
        }
        if (m_save_as_menu)
        {
            const size_t n = litrealm::export_formats().size();
            for (size_t i = 0; i < n; ++i)
            {
                if (auto* item = m_save_as_menu->FindItem(ID_MENU_SAVE_AS_FIRST + static_cast<int>(i)))
                {
                    item->Enable(has_book);
                }
            }
        }

        if (auto* item = m_viewMenu->FindItem(ID_SEARCH_BACK))
        {
            item->Enable(can_back);
        }
        if (auto* item = m_viewMenu->FindItem(ID_SEARCH_FORWARD))
        {
            item->Enable(can_forward);
        }

        m_openBookBtn->Enable(can_open);
        m_saveBtn->Enable(has_book);
        if (count > 1)
        {
            m_saveBtn->set_button_label(
                wxString::Format(wxPLURAL("Save %s book (%s)", "Save %s books (%s)", static_cast<int>(count)),
                                 format_count(count),
                                 short_fmt));
        }
        else
        {
            m_saveBtn->set_button_label(wxString::Format(_("Save as %s"), short_fmt));
        }

        m_statusBar->set_format_label(short_fmt);
        fit_action_bar();
        m_actionBar->Layout();
    }

    void MainFrame::fit_action_bar()
    {
        if (!m_actionBar || !m_openBookBtn || !m_saveBtn)
        {
            return;
        }
        const int avail = m_actionBar->GetClientSize().x - FromDIP(20);
        if (avail <= 0)
        {
            return;
        }
        const wxSize open_best = m_openBookBtn->GetBestSize();
        const wxSize save_best = m_saveBtn->GetBestSize();
        const int    max_save  = std::max(FromDIP(72), avail - open_best.x - FromDIP(6));
        const int    target_w  = std::min(save_best.x, max_save);
        const wxSize next_min(target_w, save_best.y);
        if (m_saveBtn->GetMinSize() != next_min)
        {
            m_saveBtn->SetMinSize(next_min);
        }
    }

    void MainFrame::remember_book(const litrealm::book_item& book)
    {
        auto* config = wxConfigBase::Get();
        config->Write("library/selected_book_path", to_wx_string(m_library->inpx_path));
        config->Write("library/selected_book_id", static_cast<wxLongLong_t>(book.unique_id));
        config->Flush();
    }

    void MainFrame::on_list_activated(wxListEvent&)
    {
        if (m_double_click == double_click_action::open)
        {
            open_selected_book();
        }
        else
        {
            save_selected_book();
        }
    }

    void MainFrame::on_list_col_click(wxListEvent& event)
    {
        const auto clicked_opt = m_list->column_at(event.GetColumn());
        if (!clicked_opt)
        {
            return;
        }

        const auto clicked = *clicked_opt;
        if (m_sort_spec.column == clicked)
        {
            m_sort_spec.ascending = !m_sort_spec.ascending;
        }
        else
        {
            m_sort_spec.column    = clicked;
            m_sort_spec.ascending = (clicked != sort_column::year && clicked != sort_column::date
                                     && clicked != sort_column::size && clicked != sort_column::rating);
        }

        m_list->SetSortIndicator(m_sort_spec);
        save_view_settings();

        if (m_loading || !m_library)
        {
            return;
        }

        if (!m_current_query.empty())
        {
            start_search();
        }
        else
        {
            apply_filter();
        }
    }

    void MainFrame::on_list_col_right_click(wxListEvent&)
    {
        const auto& visible = m_list->visible_columns();
        wxMenu      menu;

        for (size_t i = 0; i < sort_column_count; ++i)
        {
            const auto col     = static_cast<sort_column>(i);
            const bool checked = std::ranges::find(visible, col) != visible.end();
            auto*      item    = menu.AppendCheckItem(ID_COL_TOGGLE_FIRST + static_cast<int>(i), m_list->column_label(col));
            item->Check(checked);
            if (checked && visible.size() <= 1)
            {
                item->Enable(false);
            }
        }
        menu.AppendSeparator();
        menu.Append(ID_RESET_COLUMNS, _("Reset columns"));

        menu.Bind(wxEVT_MENU, [this](wxCommandEvent& cmd)
        {
            const int id = cmd.GetId();
            if (id == ID_RESET_COLUMNS)
            {
                on_reset_columns(cmd);
                return;
            }
            const int idx = id - ID_COL_TOGGLE_FIRST;
            if (idx >= 0 && idx < static_cast<int>(sort_column_count))
            {
                toggle_column_visible(static_cast<sort_column>(idx));
            }
        });

        m_list->PopupMenu(&menu);
    }

    void MainFrame::toggle_column_visible(const sort_column column)
    {
        auto visible = m_list->visible_columns();
        auto it      = std::ranges::find(visible, column);
        if (it != visible.end())
        {
            if (visible.size() <= 1)
            {
                return;
            }
            visible.erase(it);
        }
        else
        {
            visible.push_back(column);
            std::ranges::sort(visible, [](const sort_column a, const sort_column b)
            {
                return static_cast<int>(a) < static_cast<int>(b);
            });
        }

        m_list->set_visible_columns(visible);
        sync_columns_menu();

        auto* cfg = wxConfigBase::Get();
        cfg->Write("view/visible_columns", from_utf8(format_visible_columns_str(visible)));
        cfg->Flush();
    }

    void MainFrame::sync_columns_menu()
    {
        if (!m_columns_menu)
        {
            return;
        }
        const auto& visible = m_list->visible_columns();
        for (size_t i = 0; i < sort_column_count; ++i)
        {
            if (auto* item = m_columns_menu->FindItem(ID_COL_TOGGLE_FIRST + static_cast<int>(i)))
            {
                const bool checked = std::ranges::find(visible, static_cast<sort_column>(i)) != visible.end();
                item->Check(checked);
                item->Enable(!checked || visible.size() > 1);
            }
        }
    }

    void MainFrame::save_column_settings(const std::vector<sort_column>&           visible,
                                         const std::array<int, sort_column_count>& shares)
    {
        auto* cfg = wxConfigBase::Get();
        cfg->Write("view/visible_columns", from_utf8(format_visible_columns_str(visible)));
        cfg->Write("view/column_shares_v2", from_utf8(format_column_shares_v2(shares)));
        cfg->Flush();
        sync_columns_menu();
    }

    void MainFrame::on_cover_timer(wxTimerEvent&)
    {
        request_cover();
    }

    void MainFrame::on_banner_timer(wxTimerEvent&)
    {
        m_banner->dismiss();
    }

    void MainFrame::on_cover_ready(wxThreadEvent& event)
    {
        const auto result = event.GetPayload<std::shared_ptr<cover_result>>();

        if (!result || !m_selected_book || result->generation != m_cover_service->generation())
        {
            return;
        }

        if (!result->annotation_html.empty())
        {
            const wxPoint scroll = m_details->GetViewStart();
            m_details_annotation = "<h4>" + html_escape(_("Annotation")) + "</h4>"
                                   + from_utf8(result->annotation_html) + "<hr>";
            render_details_html();
            m_details->Scroll(scroll.y > 0 ? scroll : wxPoint(0, 0));
        }

        if (!result->error.empty() || result->bytes.empty())
        {
            if (!result->error.empty())
            {
                std::println("Cover failed: {}", result->error);
            }
            m_hero->clear_cover();
            return;
        }

        m_hero->set_cover(m_selected_book->unique_id, result->bytes);
    }

    void MainFrame::on_list_right_click(wxListEvent& event)
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const long  index   = event.GetIndex() >= 0 ? event.GetIndex() : m_list->GetSelectedBookIndex();
        const auto* focused = m_list->GetBook(index);

        if (!focused)
        {
            return;
        }

        if (!m_list->IsSelected(index))
        {
            m_list->ClearSelection();
            m_list->Select(index);
            m_list->Focus(index);
        }

        const size_t selected_count = m_list->GetSelectedCount();
        const bool   has_series     = !focused->series.name.empty();
        const bool   has_author     = !focused->authors.empty();

        wxMenu menu;
        menu.Append(ID_CTX_OPEN, _("Open book"));
        menu.Enable(ID_CTX_OPEN, selected_count <= 1);

        if (selected_count > 1)
        {
            menu.Append(ID_CTX_SAVE,
                        wxString::Format(wxPLURAL("Save %s book...", "Save %s books...", static_cast<int>(selected_count)),
                                         format_count(selected_count)));
        }
        else
        {
            menu.Append(ID_CTX_SAVE, _("Save book"));
        }

        auto*      save_as_menu = new wxMenu{};
        const auto formats      = litrealm::export_formats();
        for (size_t i = 0; i < formats.size(); ++i)
        {
            const auto& info = formats[i];
            save_as_menu->Append(ID_CTX_SAVE_AS_FIRST + static_cast<int>(i),
                                 wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
        }
        menu.AppendSubMenu(save_as_menu,
                           selected_count > 1
                               ? wxString::Format(wxPLURAL("Save %s book as...", "Save %s books as...", static_cast<int>(selected_count)),
                                                  format_count(selected_count))
                               : _("Save as..."));

        menu.Append(ID_CTX_SAVE_TO_FOLDER, _("Save to folder..."));
        menu.Append(ID_CTX_SAVE_SERIES, _("Save entire series"));
        menu.Enable(ID_CTX_SAVE_SERIES, has_series);

        menu.AppendSeparator();
        menu.Append(ID_CTX_TOGGLE_FAV, _("Toggle favorite") + "\tCtrl+D");

        auto* status_menu = new wxMenu{};
        status_menu->Append(ID_CTX_STATUS_NONE, _("No status"));
        status_menu->Append(ID_CTX_STATUS_WANT, _("Want to read"));
        status_menu->Append(ID_CTX_STATUS_READING, _("Reading"));
        status_menu->Append(ID_CTX_STATUS_READ, _("Read"));
        menu.AppendSubMenu(status_menu, _("Set reading status"));

        const auto shelves      = m_user_store.known_shelves(m_collection_key);
        auto*      shelves_menu = new wxMenu{};
        const auto* focused_u   = m_user_view ? m_user_view->find(focused->unique_id) : nullptr;
        for (size_t i = 0; i < shelves.size() && i < 60; ++i)
        {
            auto* item = shelves_menu->AppendCheckItem(ID_CTX_SHELF_FIRST + static_cast<int>(i),
                                                       escape_menu_label(from_utf8(shelves[i])));
            if (focused_u && std::ranges::find(focused_u->shelves, shelves[i]) != focused_u->shelves.end())
            {
                item->Check(true);
            }
        }
        if (!shelves.empty())
        {
            shelves_menu->AppendSeparator();
        }
        shelves_menu->Append(ID_CTX_NEW_SHELF, _("New shelf..."));
        menu.AppendSubMenu(shelves_menu, _("Shelves"));

        menu.AppendSeparator();
        menu.Append(ID_CTX_FIND_AUTHOR, _("Show all books by author"));
        menu.Enable(ID_CTX_FIND_AUTHOR, has_author);
        menu.Append(ID_CTX_FIND_SERIES, _("Show series"));
        menu.Enable(ID_CTX_FIND_SERIES, has_series);

        menu.AppendSeparator();
        menu.Append(ID_CTX_COPY_INFO, _("Copy title and author"));
        menu.Append(ID_CTX_COPY_LIBID, _("Copy LibID"));

        menu.Bind(wxEVT_MENU, [this, library = m_library, focused, shelves](wxCommandEvent& cmd)
        {
            if (!library || library != m_library)
            {
                return;
            }

            const int id = cmd.GetId();
            if (id >= ID_CTX_SHELF_FIRST && id < ID_CTX_SHELF_FIRST + static_cast<int>(shelves.size()))
            {
                auto books = m_list->GetSelectedBooks();
                if (books.empty()) books.push_back(focused);
                toggle_shelf_books(books, shelves[static_cast<size_t>(id - ID_CTX_SHELF_FIRST)]);
                return;
            }
            if (id >= ID_CTX_SAVE_AS_FIRST && id < ID_CTX_SAVE_AS_FIRST + static_cast<int>(litrealm::export_formats().size()))
            {
                const auto format = litrealm::export_formats()[static_cast<size_t>(id - ID_CTX_SAVE_AS_FIRST)].format;
                save_selected_book(format);
                return;
            }

            switch (id)
            {
            case ID_CTX_TOGGLE_FAV:
            {
                auto books = m_list->GetSelectedBooks();
                if (books.empty()) books.push_back(focused);
                toggle_favorite_books(books);
                break;
            }
            case ID_CTX_STATUS_NONE:
            case ID_CTX_STATUS_WANT:
            case ID_CTX_STATUS_READING:
            case ID_CTX_STATUS_READ:
            {
                auto books = m_list->GetSelectedBooks();
                if (books.empty()) books.push_back(focused);
                const auto st = static_cast<litrealm::reading_status>(id - ID_CTX_STATUS_NONE);
                set_status_books(books, st);
                break;
            }
            case ID_CTX_NEW_SHELF:
            {
                auto books = m_list->GetSelectedBooks();
                if (books.empty()) books.push_back(focused);
                prompt_add_shelf_books(books);
                break;
            }
            case ID_CTX_OPEN:
                open_selected_book();
                break;
            case ID_CTX_SAVE:
                save_selected_book();
                break;
            case ID_CTX_SAVE_TO_FOLDER:
            {
                wxCommandEvent dummy;
                on_save_to_folder(dummy);
                break;
            }
            case ID_CTX_SAVE_SERIES:
            {
                if (!m_library || focused->series.name.empty())
                {
                    break;
                }

                std::vector<const litrealm::book_item*> series_books;
                for (const auto& [id, book] : m_library->data)
                {
                    if (m_filter == book_filter_mode::active && book.is_deleted) continue;
                    if (m_filter == book_filter_mode::deleted && !book.is_deleted) continue;
                    if (book.series.name == focused->series.name)
                    {
                        series_books.push_back(&book);
                    }
                }
                sort_books(series_books, {.column = sort_column::series, .ascending = true}, nullptr, m_genre_labels.get());
                save_books_batch(std::move(series_books));
                break;
            }
            case ID_CTX_FIND_AUTHOR:
                if (!focused->authors.empty())
                {
                    run_operator_search("author:" + litrealm::quote_query_value(focused->authors.front().full_name()));
                }
                break;
            case ID_CTX_FIND_SERIES:
                if (!focused->series.name.empty())
                {
                    run_operator_search("series:" + litrealm::quote_query_value(focused->series.name));
                }
                break;
            case ID_CTX_COPY_INFO:
                if (wxTheClipboard->Open())
                {
                    const wxString text = format_authors(*focused, false) + " - " + from_utf8(focused->title);
                    wxTheClipboard->SetData(new wxTextDataObject{text});
                    wxTheClipboard->Close();
                }
                break;
            case ID_CTX_COPY_LIBID:
                if (wxTheClipboard->Open())
                {
                    wxTheClipboard->SetData(new wxTextDataObject{wxString::Format("%u", focused->unique_id)});
                    wxTheClipboard->Close();
                }
                break;
            }
        });

        m_list->PopupMenu(&menu);
    }

    void MainFrame::run_operator_search(const std::string& query, const bool allow_short)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        m_search_timer.Stop();
        m_current_query_allow_short = allow_short;
        m_toolbar->search_box()->ChangeValue(from_utf8(query));
        start_search();
    }

    void MainFrame::on_details_link_clicked(wxHtmlLinkEvent& event)
    {
        if (m_loading || !m_library)
        {
            return;
        }

        const std::string href = event.GetLinkInfo().GetHref().ToStdString(wxConvUTF8);
        if (href.starts_with("litrealm://author/"))
        {
            run_operator_search("author:" + litrealm::quote_query_value(url_decode_utf8(std::string_view{href}.substr(18))));
        }
        else if (href.starts_with("litrealm://series/"))
        {
            run_operator_search("series:" + litrealm::quote_query_value(url_decode_utf8(std::string_view{href}.substr(18))));
        }
        else if (href.starts_with("litrealm://genre/"))
        {
            run_operator_search("genre:" + litrealm::quote_query_value(url_decode_utf8(std::string_view{href}.substr(17))));
        }
        else if (href.starts_with("litrealm://keyword/"))
        {
            const std::string kw = url_decode_utf8(std::string_view{href}.substr(19));
            run_operator_search(litrealm::quote_query_value(kw));
        }
        else if (href.starts_with("litrealm://shelf/"))
        {
            const std::string shelf = url_decode_utf8(std::string_view{href}.substr(17));
            run_operator_search("shelf:" + litrealm::quote_query_value(shelf), true);
        }
        else if (href.starts_with("litrealm://edition/"))
        {
            uint32_t target_id{};
            if (litrealm::detail::parse_u32(std::string_view{href}.substr(19), target_id))
            {
                if (const auto it = m_library->data.find(target_id); it != m_library->data.end())
                {
                    m_inspected_edition_override =
                        (m_selected_canonical_book && &it->second == m_selected_canonical_book) ? nullptr : &it->second;
                    update_details(it->second);
                }
            }
        }
    }

    void MainFrame::on_hero_link_clicked(wxCommandEvent& event)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        const std::string action = event.GetString().ToStdString(wxConvUTF8);
        if (action.starts_with("author:"))
        {
            run_operator_search("author:" + litrealm::quote_query_value(std::string_view{action}.substr(7)));
        }
        else if (action.starts_with("series:"))
        {
            run_operator_search("series:" + litrealm::quote_query_value(std::string_view{action}.substr(7)));
        }
        else if (action.starts_with("genre:"))
        {
            run_operator_search("genre:" + litrealm::quote_query_value(std::string_view{action}.substr(6)));
        }
    }

    void MainFrame::on_save_dropdown(wxCommandEvent&)
    {
        if (!m_library || m_loading)
        {
            return;
        }

        wxMenu     menu;
        const auto formats = litrealm::export_formats();
        for (size_t i = 0; i < formats.size(); ++i)
        {
            const auto& info = formats[i];
            menu.Append(ID_CTX_SAVE_AS_FIRST + static_cast<int>(i),
                        wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
        }
        menu.Bind(wxEVT_MENU, [this](wxCommandEvent& cmd)
        {
            const int  idx     = cmd.GetId() - ID_CTX_SAVE_AS_FIRST;
            const auto formats = litrealm::export_formats();
            if (idx >= 0 && static_cast<size_t>(idx) < formats.size())
            {
                save_selected_book(formats[static_cast<size_t>(idx)].format);
            }
        });

        const wxRect r = m_saveBtn->dropdown_screen_rect();
        PopupMenu(&menu, ScreenToClient(wxPoint(r.GetLeft(), r.GetBottom())));
    }

    void MainFrame::on_status_format_click(wxCommandEvent&)
    {
        wxMenu     menu;
        const auto current = configured_export_format();
        const auto formats = litrealm::export_formats();
        for (size_t i = 0; i < formats.size(); ++i)
        {
            const auto& info = formats[i];
            auto*       item = menu.AppendRadioItem(ID_CTX_SAVE_AS_FIRST + static_cast<int>(i),
                                                    wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
            if (info.format == current)
            {
                item->Check(true);
            }
        }
        menu.Bind(wxEVT_MENU, [this](wxCommandEvent& cmd)
        {
            const int  idx     = cmd.GetId() - ID_CTX_SAVE_AS_FIRST;
            const auto formats = litrealm::export_formats();
            if (idx >= 0 && static_cast<size_t>(idx) < formats.size())
            {
                auto* config = wxConfigBase::Get();
                config->Write("export/format", from_utf8(litrealm::export_format_key(formats[static_cast<size_t>(idx)].format)));
                config->Flush();
                update_action_states();
            }
        });

        const wxRect r = m_statusBar->format_badge_screen_rect();
        PopupMenu(&menu, ScreenToClient(wxPoint(r.GetLeft(), r.GetTop())));
    }

    std::filesystem::path MainFrame::request_output_dir()
    {
        wxConfigBase* config = wxConfigBase::Get();
        wxString      directory;
        config->Read("library/output_dir", &directory);

        if (!directory.empty())
        {
            const auto      path = to_fs_path(directory);
            std::error_code ec;
            if (std::filesystem::is_directory(path, ec))
            {
                return path;
            }
        }

        wxDirDialog dialog{this, _("Select output folder"), directory, wxDD_DEFAULT_STYLE};
        if (dialog.ShowModal() != wxID_OK)
        {
            return {};
        }

        directory = dialog.GetPath();
        config->Write("library/output_dir", directory);
        config->Flush();
        return to_fs_path(directory);
    }

    litrealm::export_format MainFrame::configured_export_format() const
    {
        wxConfigBase* config = wxConfigBase::Get();
        wxString      format_key;
        config->Read("export/format", &format_key, "original");
        return litrealm::parse_export_format(format_key.ToStdString(wxConvUTF8));
    }

    litrealm::export_format MainFrame::configured_open_format() const
    {
        wxConfigBase* config = wxConfigBase::Get();
        wxString      format_key;
        config->Read("open/format", &format_key, "original");
        return litrealm::parse_export_format(format_key.ToStdString(wxConvUTF8));
    }

    litrealm::conflict_policy MainFrame::configured_conflict_policy() const
    {
        wxConfigBase* config = wxConfigBase::Get();
        wxString      key;
        config->Read("export/conflict_policy", &key, "skip");
        return litrealm::parse_conflict_policy(key.ToStdString(wxConvUTF8));
    }

    void MainFrame::save_selected_book(const std::optional<litrealm::export_format> format_override,
                                       const std::optional<std::filesystem::path>   output_dir_override)
    {
        if (!m_library)
        {
            return;
        }

        // If the user is inspecting an alternate edition on a single selected row, save that exact edition.
        if (m_list->GetSelectedCount() <= 1 && m_inspected_edition_override != nullptr)
        {
            save_books_batch({m_inspected_edition_override}, format_override, output_dir_override);
            return;
        }

        auto books = m_list->GetSelectedBooks();
        if (books.empty() && m_selected_book)
        {
            books.push_back(m_selected_book);
        }

        save_books_batch(std::move(books), format_override, output_dir_override);
    }

    void MainFrame::save_books_batch(std::vector<const litrealm::book_item*>    books,
                                     const std::optional<litrealm::export_format> format_override,
                                     const std::optional<std::filesystem::path>   output_dir_override)
    {
        if (!m_library || books.empty())
        {
            return;
        }

        const auto library = m_library;

        if (books.size() > batch_export_confirm_threshold)
        {
            const int answer = wxMessageBox(
                wxString::Format(wxPLURAL("Export %s book to the output folder?",
                                          "Export %s books to the output folder?",
                                          static_cast<int>(books.size())),
                                 format_count(books.size())),
                _("Save books"),
                wxYES_NO | wxICON_QUESTION,
                this);

            if (answer != wxYES)
            {
                return;
            }
        }

        const auto output_dir = output_dir_override ? *output_dir_override : request_output_dir();
        if (output_dir.empty())
        {
            return;
        }

        wxConfigBase* config = wxConfigBase::Get();
        wxString      filename_template;
        bool          transliterate = false;
        config->Read("export/filename_template", &filename_template, from_utf8(litrealm::default_filename_template));
        config->Read("export/transliterate", &transliterate, false);

        const auto format   = format_override.value_or(configured_export_format());
        const auto conflict = configured_conflict_policy();

        if (books.size() == 1)
        {
            set_status_message(_("Saving book..."));
        }
        else
        {
            const wxString msg = wxString::Format(_("Exporting 0/%s..."), format_count(books.size()));
            set_status_message(msg);
            m_banner_timer.Stop();
            m_banner->show_progress(msg);
        }

        m_export_service->export_books(library,
                                       std::move(books),
                                       output_dir,
                                       filename_template.ToStdString(wxConvUTF8),
                                       format,
                                       transliterate,
                                       conflict);
    }

    void MainFrame::open_selected_book()
    {
        if (!m_library || !m_selected_book)
        {
            return;
        }
        set_status_message(_("Opening book..."));
        m_export_service->open_book(m_library, *m_selected_book, app_paths_current().open_dir, configured_open_format());
    }

    void MainFrame::on_export_progress(wxThreadEvent& event)
    {
        const auto progress = event.GetPayload<std::shared_ptr<export_progress>>();
        if (!progress)
        {
            return;
        }
        const wxString msg = wxString::Format(_("Exporting %s/%s..."), format_count(progress->done), format_count(progress->total));
        set_status_message(msg);
        if (progress->total > 1)
        {
            m_banner_timer.Stop();
            m_banner->show_progress(msg);
        }
    }

    void MainFrame::on_export_done(wxThreadEvent& event)
    {
        const auto result = event.GetPayload<std::shared_ptr<export_result>>();
        if (!result)
        {
            return;
        }

        if (result->open_in_reader)
        {
            if (result->succeeded > 0 && !result->last_path.empty())
            {
                wxConfigBase* config = wxConfigBase::Get();
                wxString      reader_path;
                wxString      reader_args;
                config->Read("open/reader_path", &reader_path);
                config->Read("open/reader_args", &reader_args);
                reader_path.Trim(true);
                reader_path.Trim(false);

                const bool launched = !reader_path.empty()
                                          ? launch_external_reader(reader_path, reader_args, result->last_path)
                                          : wxLaunchDefaultApplication(to_wx_string(result->last_path));

                if (launched)
                {
                    set_status_message(_("Opened:") + " " + to_wx_string(result->last_path.filename()));
                }
                else
                {
                    wxMessageBox(!reader_path.empty()
                                     ? _("Could not launch the configured external reader for this file.")
                                     : _("Could not launch the system application for this file."),
                                 _("Open book"),
                                 wxOK | wxICON_ERROR,
                                 this);
                    set_status_message(_("Open failed"));
                }
            }
            else
            {
                std::println("Open book failed: {}", result->first_error);
                wxMessageBox(from_utf8(result->first_error), _("Open book"), wxOK | wxICON_ERROR, this);
                set_status_message(_("Open failed"));
            }
            return;
        }

        m_banner_timer.Stop();
        m_banner->dismiss();

        if (result->cancelled)
        {
            const wxString msg = wxString::Format(_("Export cancelled (%s saved)"), format_count(result->succeeded));
            set_status_message(msg);
            m_banner->show_message(msg, result->succeeded > 0 ? result->output_dir : std::filesystem::path{});
            m_banner_timer.StartOnce(6000);
            return;
        }

        auto append_file_list = [](wxString& out, const std::vector<std::filesystem::path>& files)
        {
            constexpr size_t max_listed = 10;
            const size_t     shown      = std::min(files.size(), max_listed);

            for (size_t i = 0; i < shown; ++i)
            {
                out += "\n- " + to_wx_string(files[i].filename());
            }

            if (files.size() > max_listed)
            {
                out += "\n" + wxString::Format(_("... and %s more"), format_count(files.size() - max_listed));
            }
        };

#ifdef __WXGTK__
        constexpr const char* blank_line = "\n \n";
#else
        constexpr const char* blank_line = "\n\n";
#endif

        const wxString folder = to_wx_string(result->output_dir);

        if (result->failed == 0 && result->skipped == 0)
        {
            if (result->succeeded == 1)
            {
                // Non-blocking TactileBanner for single-book success (with Open folder + dismiss).
                const wxString fname = to_wx_string(result->last_path.filename());
                set_status_message(_("Saved:") + " " + fname);
                m_banner->show_message(wxString::Format(_("Saved: %s"), fname), result->output_dir);
                m_banner_timer.StartOnce(6000);
            }
            else
            {
                set_status_message(wxString::Format(wxPLURAL("Saved %s book", "Saved %s books", static_cast<int>(result->succeeded)),
                                                    format_count(result->succeeded)));
                wxString message = wxString::Format(wxPLURAL("Saved %s book to:\n%s", "Saved %s books to:\n%s", static_cast<int>(result->succeeded)),
                                                    format_count(result->succeeded),
                                                    folder);
                append_file_list(message, result->saved_files);
                if (show_export_summary_dialog(this, message, _("Save books"), wxICON_INFORMATION))
                {
                    open_folder_path(result->output_dir);
                }
            }
            return;
        }

        if (result->failed == 0)
        {
            wxString message = wxString::Format(_("Output folder:\n%s"), folder);

            if (!result->saved_files.empty())
            {
                message += blank_line + wxString::Format(_("Saved (%s):"), format_count(result->saved_files.size()));
                append_file_list(message, result->saved_files);
            }

            if (!result->skipped_files.empty())
            {
                message += blank_line
                           + wxString::Format(wxPLURAL("Skipped (already exists, %s):",
                                                       "Skipped (already exist, %s):",
                                                       static_cast<int>(result->skipped_files.size())),
                                              format_count(result->skipped_files.size()));
                append_file_list(message, result->skipped_files);
            }

            if (result->succeeded == 0)
            {
                set_status_message(wxString::Format(wxPLURAL("Skipped %s existing file",
                                                             "Skipped %s existing files",
                                                             static_cast<int>(result->skipped)),
                                                    format_count(result->skipped)));
            }
            else
            {
                set_status_message(wxString::Format(_("Saved %s, skipped %s"),
                                                    format_count(result->succeeded),
                                                    format_count(result->skipped)));
            }

            const wxString title = (result->succeeded + result->skipped) == 1 ? _("Save book") : _("Save books");
            if (show_export_summary_dialog(this, message, title, wxICON_WARNING))
            {
                open_folder_path(result->output_dir);
            }
            return;
        }

        std::println("Export failed ({} succeeded, {} skipped, {} failed): {}",
                     result->succeeded,
                     result->skipped,
                     result->failed,
                     result->first_error);

        if (result->succeeded == 0 && result->skipped == 0)
        {
            const wxString title   = result->failed == 1 ? _("Save book") : _("Save books");
            const wxString message = result->failed == 1
                                         ? from_utf8(result->first_error)
                                         : wxString::Format(_("Failed: %s\nFirst error: %s"),
                                                            format_count(result->failed),
                                                            from_utf8(result->first_error));
            show_message_with_icon(this, message, title, wxOK | wxICON_ERROR);
            set_status_message(_("Export failed"));
        }
        else
        {
            wxString message = wxString::Format(_("Output folder:\n%s"), folder);
            message += blank_line
                       + wxString::Format(_("Failed: %s\nFirst error: %s"),
                                          format_count(result->failed),
                                          from_utf8(result->first_error));

            if (!result->saved_files.empty())
            {
                message += blank_line + wxString::Format(_("Saved (%s):"), format_count(result->saved_files.size()));
                append_file_list(message, result->saved_files);
            }

            if (!result->skipped_files.empty())
            {
                message += blank_line
                           + wxString::Format(wxPLURAL("Skipped (already exists, %s):",
                                                       "Skipped (already exist, %s):",
                                                       static_cast<int>(result->skipped_files.size())),
                                              format_count(result->skipped_files.size()));
                append_file_list(message, result->skipped_files);
            }

            if (show_export_summary_dialog(this, message, _("Save books"), wxICON_WARNING))
            {
                open_folder_path(result->output_dir);
            }
            set_status_message(wxString::Format(_("Saved %s, skipped %s, failed %s"),
                                                format_count(result->succeeded),
                                                format_count(result->skipped),
                                                format_count(result->failed)));
        }
    }

    void MainFrame::on_filter_selected(const book_filter_mode mode)
    {
        if (m_filter == mode)
        {
            sync_filter_ui();
            return;
        }
        m_filter = mode;
        sync_filter_ui();
        save_view_settings();
        if (m_library)
        {
            apply_filter();
            refresh_sidebar_facets();
        }
    }

    void MainFrame::on_toggle_hide_duplicates(wxCommandEvent&)
    {
        m_hide_duplicates = !m_hide_duplicates;
        sync_filter_ui();
        save_view_settings();
        if (m_library)
        {
            apply_filter();
        }
    }

    void MainFrame::on_toggle_sidebar(wxCommandEvent&)
    {
        apply_sidebar_visibility(!m_sidebar_visible, true);
    }

    void MainFrame::apply_sidebar_visibility(const bool visible, const bool persist)
    {
        m_sidebar_visible = visible;
        if (m_outerSplitter && m_sidebar && m_splitter)
        {
            if (visible)
            {
                if (!m_outerSplitter->IsSplit())
                {
                    m_sidebar->Show();
                    m_outerSplitter->SplitVertically(m_sidebar, m_splitter, m_sidebar_width);
                }
            }
            else
            {
                if (m_outerSplitter->IsSplit())
                {
                    m_sidebar_width = std::clamp(m_outerSplitter->GetSashPosition(), FromDIP(180), FromDIP(500));
                    m_outerSplitter->Unsplit(m_sidebar);
                    m_sidebar->Hide();
                }
            }
            Layout();
        }

        sync_filter_ui();

        if (persist)
        {
            auto* cfg = wxConfigBase::Get();
            cfg->Write("view/sidebar_visible", m_sidebar_visible);
            cfg->Write("view/sidebar_width", static_cast<long>(m_sidebar_width));
            cfg->Flush();
        }

        if (visible && m_library && !m_loading)
        {
            const auto tab = m_sidebar->current_tab();
            if (tab == sidebar_tab::authors)
            {
                m_facet_index->request_authors(m_library, m_library_epoch, current_books_filter());
            }
            else if (tab == sidebar_tab::series)
            {
                m_facet_index->request_series(m_library, m_library_epoch, current_books_filter());
            }
        }
    }

    void MainFrame::refresh_sidebar_facets()
    {
        if (!m_library || !m_facet_index || !m_sidebar)
        {
            return;
        }
        const auto filter = current_books_filter();
        m_sidebar->set_user_library(litrealm::build_user_library_facets(*m_library, m_user_view.get(), filter));
        m_facet_index->request_low_cardinality(m_library, m_library_epoch, filter);
        m_sidebar->mark_high_cardinality_stale();
    }

    void MainFrame::on_facets_ready(wxThreadEvent& event)
    {
        const auto payload = event.GetPayload<std::shared_ptr<facet_ready_payload>>();
        if (!payload || !m_library || m_loading || payload->library_epoch != m_library_epoch
            || payload->filter != current_books_filter())
        {
            return;
        }

        if (payload->kind == facet_kind::low_cardinality)
        {
            m_sidebar->set_low_cardinality(payload->low);
        }
        else if (payload->kind == facet_kind::authors)
        {
            m_sidebar->set_authors(payload->list);
        }
        else if (payload->kind == facet_kind::series)
        {
            m_sidebar->set_series(payload->list);
        }
    }

    void MainFrame::on_facet_activated(wxCommandEvent& event)
    {
        if (m_loading || !m_library)
        {
            return;
        }
        const std::string clause = event.GetString().ToStdString(wxConvUTF8);
        const auto        mode   = static_cast<litrealm::facet_click_mode>(event.GetInt());
        const std::string cur    = m_toolbar->search_box()->GetValue().ToStdString(wxConvUTF8);
        const std::string next   = litrealm::apply_facet_clause(cur, clause, mode);
        run_operator_search(next, true);
    }

    void MainFrame::on_facet_tab_needed(wxCommandEvent& event)
    {
        if (m_loading || !m_library || !m_facet_index)
        {
            return;
        }
        const auto tab = static_cast<sidebar_tab>(event.GetInt());
        if (tab == sidebar_tab::authors)
        {
            m_facet_index->request_authors(m_library, m_library_epoch, current_books_filter());
        }
        else if (tab == sidebar_tab::series)
        {
            m_facet_index->request_series(m_library, m_library_epoch, current_books_filter());
        }
    }

    void MainFrame::on_reset_columns(wxCommandEvent&)
    {
        m_list->reset_columns();
        sync_columns_menu();
    }

    void MainFrame::on_search_help(wxCommandEvent&)
    {
        show_search_syntax_dialog(this, m_palette);
    }

    void MainFrame::on_settings(wxCommandEvent&)
    {
        wxConfigBase* config = wxConfigBase::Get();

        settings_values current;
        config->Read("library/inpx_path", &current.inpx_path);
        config->Read("library/output_dir", &current.output_dir);
        config->Read("ui/language", &current.language);
        config->Read("export/filename_template", &current.filename_template, from_utf8(litrealm::default_filename_template));
        config->Read("export/transliterate", &current.transliterate, false);
        config->Read("open/reader_path", &current.reader_path);
        config->Read("open/reader_args", &current.reader_args);
        current.export_format = configured_export_format();
        current.conflict      = configured_conflict_policy();
        current.open_format   = configured_open_format();
        current.theme         = m_theme_mode;
        current.double_click  = m_double_click;

        const wxFileName executable{wxStandardPaths::Get().GetExecutablePath()};
        const auto       i18n_dir = resolve_assets_dir(to_fs_path(executable.GetPath())) / "i18n";

        SettingsDialog dialog{this, current, m_selected_book, i18n_dir};
        if (dialog.ShowModal() != wxID_OK)
        {
            return;
        }

        const auto values           = dialog.values();
        const bool language_changed =
            canonical_language_code(values.language.ToStdString(wxConvUTF8)) !=
            canonical_language_code(current.language.ToStdString(wxConvUTF8));
        const bool inpx_changed     = values.inpx_path != current.inpx_path;
        const bool theme_changed    = values.theme != current.theme;

        if (inpx_changed)
        {
            config->Write("library/inpx_path", values.inpx_path);
        }

        config->Write("library/output_dir", values.output_dir);
        config->Write("ui/language", values.language);
        config->Write("ui/theme", from_utf8(theme_mode_key(values.theme)));
        config->Write("ui/double_click_action", from_utf8(double_click_action_key(values.double_click)));
        config->Write("export/filename_template", values.filename_template);
        config->Write("export/format", from_utf8(litrealm::export_format_key(values.export_format)));
        config->Write("export/transliterate", values.transliterate);
        config->Write("export/conflict_policy", from_utf8(litrealm::conflict_policy_key(values.conflict)));
        config->Write("open/format", from_utf8(litrealm::export_format_key(values.open_format)));
        config->Write("open/reader_path", values.reader_path);
        config->Write("open/reader_args", values.reader_args);
        config->Flush();

        m_theme_mode   = values.theme;
        m_double_click = values.double_click;

        if (theme_changed)
        {
            apply_app_appearance(m_theme_mode);
            CallAfter([this] { apply_theme(); });
        }

        update_action_states();

        if (language_changed)
        {
            wxMessageBox(_("The language change takes effect after restart."), _("Settings"), wxOK | wxICON_INFORMATION, this);
        }

        std::error_code inpx_ec;
        const bool      can_open_saved =
            !m_library && !m_loading && !values.inpx_path.empty()
            && std::filesystem::is_regular_file(to_fs_path(values.inpx_path), inpx_ec);

        if (inpx_changed || can_open_saved)
        {
            request_library(to_fs_path(values.inpx_path));
        }
    }

    void MainFrame::on_save_book(wxCommandEvent&)
    {
        save_selected_book();
    }

    void MainFrame::on_save_to_folder(wxCommandEvent&)
    {
        if (!m_library)
        {
            return;
        }
        wxString default_dir;
        wxConfigBase::Get()->Read("library/output_dir", &default_dir);
        wxDirDialog dialog{this, _("Select destination folder"), default_dir, wxDD_DEFAULT_STYLE};
        if (dialog.ShowModal() != wxID_OK)
        {
            return;
        }
        save_selected_book(std::nullopt, to_fs_path(dialog.GetPath()));
    }

    void MainFrame::on_open_book(wxCommandEvent&)
    {
        open_selected_book();
    }

    void MainFrame::on_open_output_folder(wxCommandEvent&)
    {
        open_output_folder();
    }

    void MainFrame::sync_opds_status_badge()
    {
        if (!m_statusBar) return;
        if (m_opds_server && m_opds_server->is_running())
        {
            m_statusBar->set_opds_label(wxString::Format("OPDS :%u", m_opds_server->bound_port()));
        }
        else
        {
            m_statusBar->set_opds_label(wxEmptyString);
        }
    }

    void MainFrame::on_opds_server(wxCommandEvent&)
    {
        if (!m_opds_server)
        {
            m_opds_server = std::make_unique<litrealm::opds::opds_server>();
        }

        OpdsDialog dlg{
            this,
            *m_opds_server,
            [this](const opds_ui_settings& s) -> std::expected<uint16_t, std::string>
            {
                auto res = m_opds_server->start(s.config);
                if (res)
                {
                    if (m_library && !m_loading)
                    {
                        m_opds_server->set_user_library(m_user_view);
                        m_opds_server->set_library_async(m_library, m_genre_labels);
                    }
                    sync_opds_status_badge();
                }
                return res;
            },
            [this]()
            {
                m_opds_server->stop();
                sync_opds_status_badge();
            }};

        dlg.ShowModal();
        sync_opds_status_badge();
    }

    void MainFrame::on_clear_recent(wxCommandEvent&)
    {
        m_recent_libraries.clear();
        auto* config = wxConfigBase::Get();
        for (size_t i = 0; i < max_recent_libraries; ++i)
        {
            config->DeleteEntry(wxString::Format("library/recent_%zu", i));
        }
        config->Flush();
        rebuild_recent_menu();
    }

    void MainFrame::on_about(wxCommandEvent&)
    {
        show_about_dialog(this);
    }

    void MainFrame::on_exit(wxCommandEvent&)
    {
        Close(true);
    }

    void MainFrame::clear_search_history()
    {
        m_search_history.clear();
        m_search_history_index = 0;
        update_action_states();
    }

    void MainFrame::record_search_history(const std::string& query, const bool allow_short)
    {
        if (query.empty())
        {
            return;
        }

        if (m_search_history_index < m_search_history.size())
        {
            m_search_history.resize(m_search_history_index);
        }

        if (!m_search_history.empty() && m_search_history.back().query == query)
        {
            m_search_history.back().allow_short = allow_short;
            m_search_history_index              = m_search_history.size();
            update_action_states();
            return;
        }

        if (m_search_history.size() >= max_search_history)
        {
            m_search_history.erase(m_search_history.begin());
        }

        m_search_history.push_back(session_history_entry{query, allow_short});
        m_search_history_index = m_search_history.size();
        update_action_states();
    }

    void MainFrame::navigate_search_history(const int delta)
    {
        if (m_loading || !m_library || m_search_history.empty())
        {
            return;
        }

        const int target = static_cast<int>(m_search_history_index) - 1 + delta;
        if (target < 0 || target >= static_cast<int>(m_search_history.size()))
        {
            return;
        }

        const auto& entry           = m_search_history[static_cast<size_t>(target)];
        m_search_history_index      = static_cast<size_t>(target) + 1;
        m_navigating_history        = true;
        m_current_query_allow_short = entry.allow_short;
        m_search_timer.Stop();
        m_toolbar->search_box()->ChangeValue(from_utf8(entry.query));
        start_search();
        m_navigating_history = false;
        update_action_states();
    }

    void MainFrame::load_recent_and_saved_searches()
    {
        m_recent_searches.clear();
        m_saved_searches.clear();

        wxConfigBase* cfg = wxConfigBase::Get();
        for (size_t i = 0; i < max_recent_searches; ++i)
        {
            wxString q;
            if (cfg->Read(wxString::Format("search/recent_%zu", i), &q) && !q.empty())
            {
                m_recent_searches.push_back(q.ToStdString(wxConvUTF8));
            }
        }

        long saved_count = 0;
        cfg->Read("search/saved/count", &saved_count, 0);
        saved_count = std::clamp<long>(saved_count, 0, 100);
        for (long i = 0; i < saved_count; ++i)
        {
            wxString name;
            wxString query;
            if (cfg->Read(wxString::Format("search/saved/name_%ld", i), &name)
                && cfg->Read(wxString::Format("search/saved/query_%ld", i), &query)
                && !name.empty() && !query.empty())
            {
                m_saved_searches.push_back(saved_search{name.ToStdString(wxConvUTF8), query.ToStdString(wxConvUTF8)});
            }
        }
    }

    void MainFrame::record_recent_search(const std::string& query)
    {
        if (query.empty())
        {
            return;
        }
        std::erase(m_recent_searches, query);
        m_recent_searches.insert(m_recent_searches.begin(), query);
        if (m_recent_searches.size() > max_recent_searches)
        {
            m_recent_searches.resize(max_recent_searches);
        }

        wxConfigBase* cfg = wxConfigBase::Get();
        for (size_t i = 0; i < max_recent_searches; ++i)
        {
            const wxString key = wxString::Format("search/recent_%zu", i);
            if (i < m_recent_searches.size())
            {
                cfg->Write(key, from_utf8(m_recent_searches[i]));
            }
            else
            {
                cfg->DeleteEntry(key);
            }
        }
        cfg->Flush();
    }

    void MainFrame::save_saved_searches()
    {
        wxConfigBase* cfg = wxConfigBase::Get();
        cfg->DeleteGroup("search/saved");
        cfg->Write("search/saved/count", static_cast<long>(m_saved_searches.size()));
        for (size_t i = 0; i < m_saved_searches.size(); ++i)
        {
            cfg->Write(wxString::Format("search/saved/name_%zu", i), from_utf8(m_saved_searches[i].name));
            cfg->Write(wxString::Format("search/saved/query_%zu", i), from_utf8(m_saved_searches[i].query));
        }
        cfg->Flush();
    }

    void MainFrame::show_manage_saved_searches_dialog()
    {
        wxDialog dlg{this,
                     wxID_ANY,
                     _("Saved searches"),
                     wxDefaultPosition,
                     FromDIP(wxSize(520, 360)),
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER};

        auto* root = new wxBoxSizer(wxVERTICAL);
        auto* list = new wxListBox(&dlg, wxID_ANY);

        auto refresh_list = [&]
        {
            list->Clear();
            for (const auto& s : m_saved_searches)
            {
                list->Append(wxString::Format("%s  —  %s", from_utf8(s.name), from_utf8(s.query)));
            }
        };
        refresh_list();

        root->Add(list, 1, wxEXPAND | wxALL, dlg.FromDIP(10));

        auto* btn_row    = new wxBoxSizer(wxHORIZONTAL);
        auto* add_btn    = new wxButton(&dlg, wxID_ANY, _("Add..."));
        auto* rename_btn = new wxButton(&dlg, wxID_ANY, _("Edit..."));
        auto* del_btn    = new wxButton(&dlg, wxID_ANY, _("Delete"));
        auto* close_btn  = new wxButton(&dlg, wxID_OK, _("Close"));

        btn_row->Add(add_btn, 0, wxRIGHT, dlg.FromDIP(6));
        btn_row->Add(rename_btn, 0, wxRIGHT, dlg.FromDIP(6));
        btn_row->Add(del_btn, 0, wxRIGHT, dlg.FromDIP(6));
        btn_row->AddStretchSpacer(1);
        btn_row->Add(close_btn, 0);
        root->Add(btn_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(10));

        add_btn->Bind(wxEVT_BUTTON, [&](wxCommandEvent&)
        {
            const wxString default_q = m_toolbar->search_box()->GetValue();
            wxTextEntryDialog q_dlg{&dlg, _("Search query:"), _("Add saved search"), default_q};
            if (q_dlg.ShowModal() != wxID_OK) return;
            wxString q = q_dlg.GetValue().Trim(true).Trim(false);
            if (q.empty()) return;

            wxTextEntryDialog n_dlg{&dlg, _("Name for this search:"), _("Add saved search"), q};
            if (n_dlg.ShowModal() != wxID_OK) return;
            wxString n = n_dlg.GetValue().Trim(true).Trim(false);
            if (n.empty()) n = q;

            m_saved_searches.push_back(saved_search{n.ToStdString(wxConvUTF8), q.ToStdString(wxConvUTF8)});
            save_saved_searches();
            refresh_list();
        });

        rename_btn->Bind(wxEVT_BUTTON, [&](wxCommandEvent&)
        {
            const int sel = list->GetSelection();
            if (sel == wxNOT_FOUND || static_cast<size_t>(sel) >= m_saved_searches.size()) return;
            auto& entry = m_saved_searches[static_cast<size_t>(sel)];

            wxTextEntryDialog n_dlg{&dlg, _("Name:"), _("Edit saved search"), from_utf8(entry.name)};
            if (n_dlg.ShowModal() != wxID_OK) return;
            wxString n = n_dlg.GetValue().Trim(true).Trim(false);
            if (n.empty()) return;

            wxTextEntryDialog q_dlg{&dlg, _("Search query:"), _("Edit saved search"), from_utf8(entry.query)};
            if (q_dlg.ShowModal() != wxID_OK) return;
            wxString q = q_dlg.GetValue().Trim(true).Trim(false);
            if (q.empty()) return;

            entry.name  = n.ToStdString(wxConvUTF8);
            entry.query = q.ToStdString(wxConvUTF8);
            save_saved_searches();
            refresh_list();
            list->SetSelection(sel);
        });

        del_btn->Bind(wxEVT_BUTTON, [&](wxCommandEvent&)
        {
            const int sel = list->GetSelection();
            if (sel == wxNOT_FOUND || static_cast<size_t>(sel) >= m_saved_searches.size()) return;
            m_saved_searches.erase(m_saved_searches.begin() + sel);
            save_saved_searches();
            refresh_list();
        });

        dlg.SetSizer(root);
        dlg.SetEscapeId(wxID_OK);
        dlg.CentreOnParent();
        dlg.ShowModal();
    }

    void MainFrame::on_search_history_menu(wxCommandEvent&)
    {
        if (m_loading || !m_library)
        {
            return;
        }

        wxMenu menu;

        if (!m_saved_searches.empty())
        {
            auto* hdr = menu.Append(wxID_ANY, _("Saved searches"));
            hdr->Enable(false);
            const size_t limit = std::min<size_t>(m_saved_searches.size(), 50);
            for (size_t i = 0; i < limit; ++i)
            {
                menu.Append(ID_SAVED_SEARCH_FIRST + static_cast<int>(i),
                            escape_menu_label(from_utf8(m_saved_searches[i].name)));
            }
            menu.AppendSeparator();
        }

        auto* save_cur = menu.Append(ID_SAVE_CURRENT_SEARCH, _("Save current search..."));
        save_cur->Enable(!m_toolbar->search_box()->IsEmpty());
        menu.Append(ID_MANAGE_SAVED_SEARCHES, _("Manage saved searches..."));

        if (!m_recent_searches.empty())
        {
            menu.AppendSeparator();
            auto* hdr = menu.Append(wxID_ANY, _("Recent searches"));
            hdr->Enable(false);
            const size_t limit = std::min<size_t>(m_recent_searches.size(), 15);
            for (size_t i = 0; i < limit; ++i)
            {
                menu.Append(ID_RECENT_SEARCH_FIRST + static_cast<int>(i),
                            escape_menu_label(from_utf8(m_recent_searches[i])));
            }
            menu.AppendSeparator();
            menu.Append(ID_CLEAR_RECENT_SEARCHES, _("Clear recent searches"));
        }

        menu.Bind(wxEVT_MENU, [this](wxCommandEvent& cmd)
        {
            const int id = cmd.GetId();
            if (id == ID_SAVE_CURRENT_SEARCH)
            {
                const wxString q = m_toolbar->search_box()->GetValue().Trim(true).Trim(false);
                if (q.empty()) return;
                wxTextEntryDialog dlg{this, _("Name for this search:"), _("Save current search"), q};
                if (dlg.ShowModal() == wxID_OK)
                {
                    wxString name = dlg.GetValue().Trim(true).Trim(false);
                    if (name.empty()) name = q;
                    m_saved_searches.push_back(saved_search{name.ToStdString(wxConvUTF8), q.ToStdString(wxConvUTF8)});
                    save_saved_searches();
                }
                return;
            }
            if (id == ID_MANAGE_SAVED_SEARCHES)
            {
                show_manage_saved_searches_dialog();
                return;
            }
            if (id == ID_CLEAR_RECENT_SEARCHES)
            {
                m_recent_searches.clear();
                wxConfigBase* cfg = wxConfigBase::Get();
                for (size_t i = 0; i < max_recent_searches; ++i)
                {
                    cfg->DeleteEntry(wxString::Format("search/recent_%zu", i));
                }
                cfg->Flush();
                return;
            }
            if (id >= ID_SAVED_SEARCH_FIRST && id < ID_SAVED_SEARCH_FIRST + static_cast<int>(m_saved_searches.size()))
            {
                run_operator_search(m_saved_searches[static_cast<size_t>(id - ID_SAVED_SEARCH_FIRST)].query, true);
                return;
            }
            if (id >= ID_RECENT_SEARCH_FIRST && id < ID_RECENT_SEARCH_FIRST + static_cast<int>(m_recent_searches.size()))
            {
                run_operator_search(m_recent_searches[static_cast<size_t>(id - ID_RECENT_SEARCH_FIRST)], true);
            }
        });

        const wxRect r = m_toolbar->search_box()->history_anchor_screen_rect();
        PopupMenu(&menu, ScreenToClient(wxPoint(r.GetLeft(), r.GetBottom())));
    }

    void MainFrame::open_folder_path(const std::filesystem::path& folder)
    {
        if (folder.empty())
        {
            wxMessageBox(_("No output folder is configured yet."), _("Open output folder"), wxOK | wxICON_INFORMATION, this);
            return;
        }

        std::error_code ec;
        if (!std::filesystem::is_directory(folder, ec))
        {
            wxMessageBox(_("The configured output folder does not exist."), _("Open output folder"), wxOK | wxICON_ERROR, this);
            return;
        }

        wxLaunchDefaultApplication(to_wx_string(folder));
    }

    void MainFrame::open_output_folder()
    {
        wxString directory;
        wxConfigBase::Get()->Read("library/output_dir", &directory);
        open_folder_path(directory.empty() ? std::filesystem::path{} : to_fs_path(directory));
    }

    void MainFrame::on_char_hook(wxKeyEvent& event)
    {
        const int   key   = event.GetKeyCode();
        const bool  ctrl  = event.ControlDown();
        const bool  alt   = event.AltDown();
        const bool  shift = event.ShiftDown();
        const auto* focus = wxWindow::FindFocus();
        auto*       search = m_toolbar->search_box();

        // Ctrl+D: toggle favorite for selected book(s), unless any text entry control has focus.
        const bool in_text_input = (dynamic_cast<const wxTextEntryBase*>(focus) != nullptr) || is_descendant_or_self(focus, search);
        if (ctrl && !alt && !shift && (key == 'D' || key == 'd') && !in_text_input)
        {
            if (!m_loading && m_library)
            {
                auto books = m_list->GetSelectedBooks();
                if (books.size() <= 1 && m_inspected_edition_override)
                {
                    books = {m_inspected_edition_override};
                }
                else if (books.empty() && m_selected_book)
                {
                    books.push_back(m_selected_book);
                }
                if (!books.empty())
                {
                    toggle_favorite_books(books);
                }
            }
            return;
        }

        // Ctrl+A: select all rows when the book list has focus.
        if (ctrl && !alt && !shift && (key == 'A' || key == 'a') && is_descendant_or_self(focus, m_list))
        {
            if (m_list->IsEnabled() && m_list->GetItemCount() > 0)
            {
                wxWindowUpdateLocker lock{m_list};
                m_list->SetItemState(-1, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
                // Virtual wxListView does not emit wxEVT_LIST_ITEM_SELECTED on bulk select on GTK3/MSW.
                update_action_states();
                update_status_left();
            }
            return;
        }

        // Ctrl+F: focus search box and select text.
        if (ctrl && !alt && !shift && (key == 'F' || key == 'f'))
        {
            if (search->IsEnabled())
            {
                search->SetFocus();
                search->SelectAll();
            }
            return;
        }

        // '/': focus search box when the book list has focus.
        if (!ctrl && !alt && !shift && key == '/' && is_descendant_or_self(focus, m_list))
        {
            if (search->IsEnabled())
            {
                search->SetFocus();
                search->SelectAll();
            }
            return;
        }

        // Esc in search box: clear search if non-empty, else move focus to list.
        if (!ctrl && !alt && !shift && key == WXK_ESCAPE && is_descendant_or_self(focus, search))
        {
            if (!search->IsEmpty())
            {
                m_search_timer.Stop();
                m_search_service->cancel();
                search->ChangeValue(wxEmptyString);
                m_current_query.clear();
                m_current_query_allow_short = false;
                apply_filter();
            }
            else if (m_list->IsEnabled())
            {
                m_list->SetFocus();
            }
            return;
        }

        // Down arrow in search box: jump directly to book list.
        if (!ctrl && !alt && !shift && key == WXK_DOWN && is_descendant_or_self(focus, search))
        {
            if (m_list->IsEnabled())
            {
                m_list->SetFocus();
                if (m_list->GetSelectedCount() == 0 && m_list->GetItemCount() > 0)
                {
                    m_list->Select(0);
                    m_list->Focus(0);
                }
            }
            return;
        }

        event.Skip();
    }

    void MainFrame::load_user_library_store()
    {
        const auto file_path = app_paths_current().data_dir / "user_library.json";
        auto       loaded    = litrealm::user_library_store::load(file_path);
        if (loaded)
        {
            m_user_store = std::move(*loaded);
            return;
        }

        std::println("User library load error: {}", loaded.error());
        std::error_code ec;
        if (std::filesystem::exists(file_path, ec))
        {
            auto backup = file_path;
            backup += ".corrupt.bak";
            std::filesystem::copy_file(file_path, backup, std::filesystem::copy_options::overwrite_existing, ec);
        }
        m_user_store = {};
    }

    void MainFrame::persist_user_library_and_refresh()
    {
        if (!m_library)
        {
            return;
        }
        const auto file_path = app_paths_current().data_dir / "user_library.json";
        if (const auto saved = m_user_store.save(file_path); !saved)
        {
            std::println("User library save failed: {}", saved.error());
            set_status_message(_("Failed to save user library data"));
        }

        m_user_view = m_user_store.build_view_fast(m_collection_key, *m_library, ++m_user_view_epoch);
        if (m_opds_server && m_opds_server->is_running())
        {
            m_opds_server->set_user_library(m_user_view);
        }
        if (m_sidebar)
        {
            m_sidebar->set_user_library(
                litrealm::build_user_library_facets(*m_library, m_user_view.get(), current_books_filter()));
        }
        if (m_selected_book)
        {
            update_details(*m_selected_book);
        }
        if (!m_current_query.empty() && query_uses_user_metadata(m_current_query))
        {
            m_navigating_history = true;
            start_search();
            m_navigating_history = false;
        }
    }

    void MainFrame::sync_user_bar(const litrealm::book_item* book)
    {
        m_updating_user_bar = true;
        const auto* u       = (book && m_user_view) ? m_user_view->find(book->unique_id) : nullptr;
        const bool  fav     = u && u->favorite;
        m_favBtn->set_button_label(fav ? wxString::FromUTF8("★") : wxString::FromUTF8("☆"));
        m_statusChoice->SetSelection(u ? static_cast<int>(u->status) : 0);
        m_userRatingChoice->SetSelection((u && u->user_rating >= 0 && u->user_rating <= 5) ? (u->user_rating + 1) : 0);
        if (u && !u->shelves.empty())
        {
            m_shelvesBtn->set_button_label(wxString::Format(_("Shelves (%zu)"), u->shelves.size()));
        }
        else
        {
            m_shelvesBtn->set_button_label(_("Shelves..."));
        }
        m_noteBtn->set_button_label((u && !u->note.empty()) ? _("Note *") : _("Note..."));
        m_userBar->Layout();
        m_updating_user_bar = false;
    }

    void MainFrame::toggle_favorite_books(const std::vector<const litrealm::book_item*>& books)
    {
        if (!m_library || books.empty())
        {
            return;
        }
        // If all selected are already favorites, unfavorite all; otherwise mark all as favorite.
        bool all_fav = true;
        for (const auto* b : books)
        {
            const auto* u = m_user_view ? m_user_view->find(b->unique_id) : nullptr;
            if (!u || !u->favorite)
            {
                all_fav = false;
                break;
            }
        }
        const bool target_fav = !all_fav;
        for (const auto* b : books)
        {
            auto entry     = m_user_store.get_entry(m_collection_key, *b);
            entry.favorite = target_fav;
            m_user_store.set_entry(m_collection_key, std::move(entry));
        }
        persist_user_library_and_refresh();
    }

    void MainFrame::set_status_books(const std::vector<const litrealm::book_item*>& books,
                                     const litrealm::reading_status                 status)
    {
        if (!m_library || books.empty())
        {
            return;
        }
        for (const auto* b : books)
        {
            auto entry   = m_user_store.get_entry(m_collection_key, *b);
            entry.status = status;
            m_user_store.set_entry(m_collection_key, std::move(entry));
        }
        persist_user_library_and_refresh();
    }

    void MainFrame::toggle_shelf_books(const std::vector<const litrealm::book_item*>& books,
                                       const std::string&                             shelf)
    {
        if (!m_library || books.empty() || shelf.empty())
        {
            return;
        }
        bool all_have = true;
        for (const auto* b : books)
        {
            const auto* u = m_user_view ? m_user_view->find(b->unique_id) : nullptr;
            if (!u || std::ranges::find(u->shelves, shelf) == u->shelves.end())
            {
                all_have = false;
                break;
            }
        }
        for (const auto* b : books)
        {
            auto entry = m_user_store.get_entry(m_collection_key, *b);
            if (all_have)
            {
                std::erase(entry.shelves, shelf);
            }
            else if (std::ranges::find(entry.shelves, shelf) == entry.shelves.end())
            {
                entry.shelves.push_back(shelf);
            }
            m_user_store.set_entry(m_collection_key, std::move(entry));
        }
        persist_user_library_and_refresh();
    }

    void MainFrame::prompt_add_shelf_books(const std::vector<const litrealm::book_item*>& books)
    {
        if (!m_library || books.empty())
        {
            return;
        }
        wxTextEntryDialog dlg{this, _("Shelf name:"), _("New shelf")};
        if (dlg.ShowModal() != wxID_OK)
        {
            return;
        }
        const wxString raw = dlg.GetValue().Trim(true).Trim(false);
        if (raw.empty())
        {
            return;
        }
        const std::string shelf = raw.ToStdString(wxConvUTF8);
        for (const auto* b : books)
        {
            auto entry = m_user_store.get_entry(m_collection_key, *b);
            if (std::ranges::find(entry.shelves, shelf) == entry.shelves.end())
            {
                entry.shelves.push_back(shelf);
            }
            m_user_store.set_entry(m_collection_key, std::move(entry));
        }
        persist_user_library_and_refresh();
    }

    void MainFrame::edit_note_selected_book()
    {
        if (!m_library || !m_selected_book)
        {
            return;
        }
        auto entry = m_user_store.get_entry(m_collection_key, *m_selected_book);

        wxDialog dlg{this,
                     wxID_ANY,
                     _("Personal note"),
                     wxDefaultPosition,
                     FromDIP(wxSize(460, 280)),
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER};
        auto* root = new wxBoxSizer(wxVERTICAL);
        auto* text = new wxTextCtrl(&dlg, wxID_ANY, from_utf8(entry.note), wxDefaultPosition, wxDefaultSize, wxTE_MULTILINE);
        root->Add(text, 1, wxEXPAND | wxALL, dlg.FromDIP(10));

        auto* btns = dlg.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
        root->Add(btns, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(10));
        dlg.SetSizer(root);
        dlg.CentreOnParent();
        text->SetFocus();

        if (dlg.ShowModal() == wxID_OK)
        {
            entry.note = text->GetValue().Trim(true).ToStdString(wxConvUTF8);
            m_user_store.set_entry(m_collection_key, std::move(entry));
            persist_user_library_and_refresh();
        }
    }

    void MainFrame::on_user_shelves_click(wxCommandEvent&)
    {
        if (!m_library || !m_selected_book)
        {
            return;
        }
        const auto  shelves = m_user_store.known_shelves(m_collection_key);
        const auto* u       = m_user_view ? m_user_view->find(m_selected_book->unique_id) : nullptr;
        wxMenu      menu;
        for (size_t i = 0; i < shelves.size() && i < 60; ++i)
        {
            auto* item = menu.AppendCheckItem(ID_CTX_SHELF_FIRST + static_cast<int>(i),
                                              escape_menu_label(from_utf8(shelves[i])));
            if (u && std::ranges::find(u->shelves, shelves[i]) != u->shelves.end())
            {
                item->Check(true);
            }
        }
        if (!shelves.empty())
        {
            menu.AppendSeparator();
        }
        menu.Append(ID_CTX_NEW_SHELF, _("New shelf..."));

        menu.Bind(wxEVT_MENU, [this, shelves](wxCommandEvent& cmd)
        {
            if (!m_selected_book) return;
            const int id = cmd.GetId();
            if (id == ID_CTX_NEW_SHELF)
            {
                prompt_add_shelf_books({m_selected_book});
                return;
            }
            const int idx = id - ID_CTX_SHELF_FIRST;
            if (idx >= 0 && static_cast<size_t>(idx) < shelves.size())
            {
                toggle_shelf_books({m_selected_book}, shelves[static_cast<size_t>(idx)]);
            }
        });

        const wxPoint pos = m_shelvesBtn->ClientToScreen(wxPoint(0, m_shelvesBtn->GetSize().y));
        PopupMenu(&menu, ScreenToClient(pos));
    }

    void MainFrame::load_recent_libraries()
    {
        m_recent_libraries.clear();
        wxConfigBase* config = wxConfigBase::Get();

        for (size_t i = 0; i < max_recent_libraries; ++i)
        {
            wxString entry;
            if (config->Read(wxString::Format("library/recent_%zu", i), &entry) && !entry.empty())
            {
                m_recent_libraries.push_back(to_fs_path(entry));
            }
        }

        rebuild_recent_menu();
    }

    void MainFrame::add_recent_library(const std::filesystem::path& path)
    {
        if (path.empty())
        {
            return;
        }

        const wxString new_str = to_wx_string(path);
        std::erase_if(m_recent_libraries, [&new_str, &path](const std::filesystem::path& existing)
        {
            return same_library(new_str, existing) || existing == path;
        });

        m_recent_libraries.insert(m_recent_libraries.begin(), path);
        if (m_recent_libraries.size() > max_recent_libraries)
        {
            m_recent_libraries.resize(max_recent_libraries);
        }

        wxConfigBase* config = wxConfigBase::Get();
        for (size_t i = 0; i < max_recent_libraries; ++i)
        {
            const wxString key = wxString::Format("library/recent_%zu", i);
            if (i < m_recent_libraries.size())
            {
                config->Write(key, to_wx_string(m_recent_libraries[i]));
            }
            else
            {
                config->DeleteEntry(key);
            }
        }
        config->Flush();

        rebuild_recent_menu();
    }

    void MainFrame::rebuild_recent_menu()
    {
        if (!m_recent_menu)
        {
            return;
        }

        while (m_recent_menu->GetMenuItemCount() > 0)
        {
            m_recent_menu->Destroy(m_recent_menu->FindItemByPosition(0));
        }

        if (m_recent_libraries.empty())
        {
            auto* empty = m_recent_menu->Append(wxID_ANY, _("(Empty)"));
            empty->Enable(false);
            return;
        }

        for (size_t i = 0; i < m_recent_libraries.size(); ++i)
        {
            const wxString label = wxString::Format("%zu. %s",
                                                    i + 1,
                                                    escape_menu_label(from_utf8(format_recent_library_label(m_recent_libraries[i]))));
            m_recent_menu->Append(ID_RECENT_FIRST + static_cast<int>(i), label);
        }

        m_recent_menu->AppendSeparator();
        m_recent_menu->Append(ID_CLEAR_RECENT, _("Clear recent"));
    }

    void MainFrame::on_recent_library(wxCommandEvent& event)
    {
        const int idx = event.GetId() - ID_RECENT_FIRST;
        if (idx < 0 || static_cast<size_t>(idx) >= m_recent_libraries.size())
        {
            return;
        }
        request_library(m_recent_libraries[static_cast<size_t>(idx)]);
    }
}
