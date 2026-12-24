#include "pch.hpp"

#include "ui/BookListCtrl.hpp"

#include "ui/Format.hpp"
#include "ui/Genres.hpp"

#include <algorithm>
#include <cstdlib>

#ifdef __WXGTK3__
    #include <gtk/gtk.h>
#endif

namespace ui
{
    namespace
    {
        int column_alignment(const sort_column col) noexcept
        {
            switch (col)
            {
            case sort_column::year:
            case sort_column::size:
            case sort_column::rating:
            case sort_column::date:
                return wxLIST_FORMAT_RIGHT;
            default:
                return wxLIST_FORMAT_LEFT;
            }
        }

        int initial_column_width(const sort_column col) noexcept
        {
            switch (col)
            {
            case sort_column::author: return 220;
            case sort_column::title:  return 340;
            case sort_column::series: return 180;
            case sort_column::year:   return 60;
            case sort_column::lang:   return 55;
            case sort_column::size:   return 90;
            case sort_column::rating: return 65;
            case sort_column::format: return 70;
            case sort_column::genre:  return 140;
            case sort_column::date:   return 95;
            }
            return 100;
        }

        wxString format_ext_upper(std::string_view ext)
        {
            while (!ext.empty() && ext.front() == '.')
            {
                ext.remove_prefix(1);
            }
            std::string up;
            up.reserve(ext.size());
            for (const unsigned char c : ext)
            {
                up.push_back((c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : static_cast<char>(c));
            }
            return from_utf8(up);
        }

#ifdef __WXGTK3__
        bool uses_overlay_scrollbars(GtkWidget* widget)
        {
            if (!widget || !GTK_IS_SCROLLED_WINDOW(widget))
            {
                return false;
            }
            if (!gtk_scrolled_window_get_overlay_scrolling(GTK_SCROLLED_WINDOW(widget)))
            {
                return false;
            }
            if (GtkSettings* settings = gtk_widget_get_settings(widget))
            {
                gboolean enabled = TRUE;
                g_object_get(settings, "gtk-overlay-scrolling", &enabled, nullptr);
                if (!enabled)
                {
                    return false;
                }
            }
            if (const char* env = std::getenv("GTK_OVERLAY_SCROLLING"); env && std::string_view{env} == "0")
            {
                return false;
            }
            return true;
        }
#endif
    }

    std::vector<sort_column> BookListCtrl::default_visible_columns()
    {
        return {
            sort_column::author,
            sort_column::title,
            sort_column::series,
            sort_column::year,
            sort_column::lang,
            sort_column::size,
        };
    }

    BookListCtrl::BookListCtrl(wxWindow* parent) :
        wxListView(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_VIRTUAL | wxBORDER_NONE),
        m_visible_columns(default_visible_columns())
    {
        m_column_labels = {
            _("Author"),
            _("Title"),
            _("Series"),
            _("Year"),
            _("Lang"),
            _("Size"),
            _("Rating"),
            _("Format"),
            _("Genre"),
            _("Date"),
        };

        rebuild_columns();
        apply_theme(make_theme_palette(detect_system_dark()));

        Bind(wxEVT_SIZE, &BookListCtrl::on_size, this);
        Bind(wxEVT_LIST_COL_END_DRAG, &BookListCtrl::on_col_end_drag, this);
        schedule_column_layout();
    }

    void BookListCtrl::apply_theme(const theme_palette& palette)
    {
        SetBackgroundColour(palette.list_bg);
        SetForegroundColour(palette.list_text);

#ifdef __WXGTK__
        // wxListMainWindow::OnSysColourChanged() resets GetTargetWindow()'s own colors without changing
        // BookListCtrl's cached colors, so wxGenericListCtrl::SetBackgroundColour() can return early in
        // forced Light/Dark modes unless we also push colors directly onto GetTargetWindow().
        if (wxWindow* target = GetTargetWindow(); target && target != this)
        {
            target->SetBackgroundColour(palette.list_bg);
            target->SetForegroundColour(palette.list_text);
            target->Refresh();
        }
#endif

        m_evenAttr.SetBackgroundColour(palette.list_bg);
        m_evenAttr.SetTextColour(palette.list_text);

        m_oddAttr.SetBackgroundColour(palette.list_zebra);
        m_oddAttr.SetTextColour(palette.list_text);

        m_deletedEvenAttr.SetBackgroundColour(palette.list_bg);
        m_deletedEvenAttr.SetTextColour(palette.list_deleted_text);

        m_deletedOddAttr.SetBackgroundColour(palette.list_zebra);
        m_deletedOddAttr.SetTextColour(palette.list_deleted_text);

#ifdef __WXMSW__
        wxItemAttr header_attr;
        header_attr.SetBackgroundColour(palette.list_header_bg);
        header_attr.SetTextColour(palette.list_header_text);
        SetHeaderAttr(header_attr);
#endif

        Refresh();
    }

    void BookListCtrl::rebuild_columns()
    {
        if (m_visible_columns.empty())
        {
            m_visible_columns = {sort_column::title};
        }

        m_updating_columns = true;
        DeleteAllColumns();
        for (size_t i = 0; i < m_visible_columns.size(); ++i)
        {
            const sort_column col = m_visible_columns[i];
            InsertColumn(static_cast<long>(i),
                         column_label(col),
                         column_alignment(col),
                         FromDIP(initial_column_width(col)));
        }
        m_updating_columns = false;

        SetSortIndicator(m_sort_spec);
        schedule_column_layout();
        Refresh();
    }

    void BookListCtrl::set_visible_columns(std::vector<sort_column> columns)
    {
        if (columns.empty())
        {
            columns = {sort_column::title};
        }
        m_visible_columns = std::move(columns);
        rebuild_columns();
    }

    std::optional<sort_column> BookListCtrl::column_at(const int visual_col) const noexcept
    {
        if (visual_col < 0 || static_cast<size_t>(visual_col) >= m_visible_columns.size())
        {
            return std::nullopt;
        }
        return m_visible_columns[static_cast<size_t>(visual_col)];
    }

    wxString BookListCtrl::column_label(const sort_column column) const
    {
        const auto idx = static_cast<size_t>(column);
        return idx < m_column_labels.size() ? m_column_labels[idx] : wxString{};
    }

    void BookListCtrl::set_all_column_shares(const std::array<int, sort_column_count>& shares)
    {
        m_all_shares = shares;
        schedule_column_layout();
    }

    void BookListCtrl::reset_columns()
    {
        m_visible_columns = default_visible_columns();
        m_all_shares      = default_all_column_shares;
        rebuild_columns();
        update_column_widths();
        if (m_on_columns_changed)
        {
            m_on_columns_changed(m_visible_columns, m_all_shares);
        }
    }

    void BookListCtrl::set_on_columns_changed(
        std::function<void(const std::vector<sort_column>&, const std::array<int, sort_column_count>&)> callback)
    {
        m_on_columns_changed = std::move(callback);
    }

    void BookListCtrl::on_size(wxSizeEvent& event)
    {
        // Let wxGenericListCtrl::OnSize lay out GetTargetWindow() before measuring viewport width.
        event.Skip();
        schedule_column_layout();
    }

    void BookListCtrl::on_col_end_drag(wxListEvent& event)
    {
        event.Skip();
        if (m_updating_columns)
        {
            return;
        }

        // Defer reading column widths until after native header commits HDN_ENDTRACK on MSW.
        CallAfter([this]
        {
            if (m_updating_columns || m_visible_columns.size() <= 1)
            {
                return;
            }
            const size_t     n = m_visible_columns.size();
            std::vector<int> widths(n, 0);
            int              total = 0;
            for (size_t col = 0; col < n; ++col)
            {
                widths[col] = std::max(FromDIP(24), GetColumnWidth(static_cast<int>(col)));
                total += widths[col];
            }
            if (total <= 0)
            {
                return;
            }

            const std::vector<int> norm = normalize_column_shares_vec(widths);

            int prior_sum = 0;
            for (const sort_column col : m_visible_columns)
            {
                prior_sum += std::max(min_column_share, m_all_shares[static_cast<size_t>(col)]);
            }
            if (prior_sum <= 0)
            {
                prior_sum = column_shares_total;
            }

            for (size_t i = 0; i < n; ++i)
            {
                const auto idx   = static_cast<size_t>(m_visible_columns[i]);
                m_all_shares[idx] = std::max(min_column_share, static_cast<int>(static_cast<long long>(norm[i]) * prior_sum / column_shares_total));
            }

            if (m_on_columns_changed)
            {
                m_on_columns_changed(m_visible_columns, m_all_shares);
            }
        });
    }

    void BookListCtrl::schedule_column_layout()
    {
        if (m_layout_pending)
        {
            return;
        }
        m_layout_pending = true;
        CallAfter([this]
        {
            m_layout_pending = false;
            update_column_widths();
        });
    }

    void BookListCtrl::update_column_widths()
    {
        if (m_visible_columns.empty())
        {
            return;
        }

        int width = GetClientSize().x;
#ifdef __WXGTK__
        if (wxWindow* target = GetTargetWindow())
        {
            const int target_w = target->GetClientSize().x;
            if (target_w > 0)
            {
                width = target_w;
#ifdef __WXGTK3__
                // Under non-overlay scrollbars, GTK3 already excludes the vertical scrollbar from client size.
                // Under overlay scrollbars, reserve a small right margin when scrolling so the overlay thumb
                // does not cover the right-aligned last column.
                if (uses_overlay_scrollbars(GetHandle()) && GetItemCount() > 0 && GetCountPerPage() > 0
                    && GetItemCount() > GetCountPerPage())
                {
                    width = std::max(0, target_w - FromDIP(14));
                }
#endif
            }
        }
#endif

        if (width <= 0)
        {
            return;
        }

        std::vector<int> raw;
        raw.reserve(m_visible_columns.size());
        for (const sort_column col : m_visible_columns)
        {
            raw.push_back(m_all_shares[static_cast<size_t>(col)]);
        }
        const std::vector<int> shares = normalize_column_shares_vec(raw);

        m_updating_columns = true;
        int used           = 0;

        for (size_t column = 0; column + 1 < shares.size(); ++column)
        {
            const int column_width = std::max(FromDIP(24), width * shares[column] / column_shares_total);
            used += column_width;
            set_column_width(static_cast<int>(column), column_width);
        }

        // The last column takes the remaining viewport width without overflowing.
        set_column_width(static_cast<int>(shares.size()) - 1, std::max(FromDIP(36), width - used));
        m_updating_columns = false;
    }

    void BookListCtrl::set_column_width(const int column, const int width)
    {
        // SetColumnWidth marks the list dirty even for the same width, so skip unchanged columns.
        if (GetColumnWidth(column) != width)
        {
            SetColumnWidth(column, width);
        }
    }

    void BookListCtrl::SetBooks(std::vector<const litrealm::book_item*> books)
    {
        m_books = std::move(books);
        SetItemCount(static_cast<long>(m_books.size()));
        schedule_column_layout();
        Refresh();
    }

    void BookListCtrl::SetSortIndicator(const sort_spec spec)
    {
        m_sort_spec = spec;

        for (size_t i = 0; i < m_visible_columns.size(); ++i)
        {
            const sort_column col = m_visible_columns[i];
            wxListItem        item;
            item.SetMask(wxLIST_MASK_TEXT);

            if (col == spec.column)
            {
                item.SetText(column_label(col) + (spec.ascending ? wxString::FromUTF8(" ▲") : wxString::FromUTF8(" ▼")));
            }
            else
            {
                item.SetText(column_label(col));
            }

            SetColumn(static_cast<int>(i), item);
        }
    }

    const litrealm::book_item* BookListCtrl::GetBook(const long index) const
    {
        if (index < 0 || static_cast<size_t>(index) >= m_books.size())
        {
            return nullptr;
        }

        return m_books[static_cast<size_t>(index)];
    }

    long BookListCtrl::GetSelectedBookIndex() const
    {
        return GetFirstSelected();
    }

    size_t BookListCtrl::GetSelectedCount() const
    {
        return static_cast<size_t>(std::max(0, GetSelectedItemCount()));
    }

    void BookListCtrl::ClearSelection()
    {
        if (GetItemCount() > 0)
        {
            SetItemState(-1, 0, wxLIST_STATE_SELECTED);
        }
    }

    std::vector<const litrealm::book_item*> BookListCtrl::GetSelectedBooks() const
    {
        std::vector<const litrealm::book_item*> result;
        const size_t                            count = GetSelectedCount();
        result.reserve(count);

        for (long item = GetFirstSelected(); item != -1; item = GetNextSelected(item))
        {
            if (const auto* book = GetBook(item))
            {
                result.push_back(book);
            }
        }

        return result;
    }

    wxString BookListCtrl::OnGetItemText(const long item, const long column) const
    {
        const auto* book = GetBook(item);
        const auto  col  = column_at(static_cast<int>(column));

        if (!book || !col)
        {
            return {};
        }

        switch (*col)
        {
        case sort_column::author:
            return format_authors(*book, true);
        case sort_column::title:
            return from_utf8(book->title);
        case sort_column::series:
            return format_series(*book);
        case sort_column::year:
            return format_year(*book);
        case sort_column::lang:
            return from_utf8(book->lang);
        case sort_column::size:
            return format_size(book->file.size);
        case sort_column::rating:
            return book->rate >= 0 ? wxString::Format("%d", book->rate) : wxString{};
        case sort_column::format:
            return format_ext_upper(book->file.ext);
        case sort_column::genre:
            return book->genres.empty() ? wxString{} : genre_display_label(book->genres.front());
        case sort_column::date:
            return format_date(*book);
        }

        return {};
    }

    wxItemAttr* BookListCtrl::OnGetItemAttr(const long item) const
    {
        const auto* book = GetBook(item);
        const bool  odd  = (item & 1) != 0;

        if (book && book->is_deleted)
        {
            return odd ? &m_deletedOddAttr : &m_deletedEvenAttr;
        }

        return odd ? &m_oddAttr : &m_evenAttr;
    }
}
