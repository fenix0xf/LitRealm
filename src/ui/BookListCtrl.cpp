#include "pch.hpp"

#include "ui/BookListCtrl.hpp"

#include "ui/Format.hpp"

#include <algorithm>
#include <cstdlib>

#ifdef __WXGTK3__
    #include <gtk/gtk.h>
#endif

namespace ui
{
    namespace
    {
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
    BookListCtrl::BookListCtrl(wxWindow* parent) :
        wxListView(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_VIRTUAL | wxBORDER_NONE)
    {
        m_column_labels = {
            _("Author"),
            _("Title"),
            _("Series"),
            _("Year"),
            _("Lang"),
            _("Size"),
        };

        // Initial widths before the first layout event; afterwards columns follow m_column_shares.
        InsertColumn(0, m_column_labels[0], wxLIST_FORMAT_LEFT, 220);
        InsertColumn(1, m_column_labels[1], wxLIST_FORMAT_LEFT, 340);
        InsertColumn(2, m_column_labels[2], wxLIST_FORMAT_LEFT, 180);
        InsertColumn(3, m_column_labels[3], wxLIST_FORMAT_RIGHT, 60);
        InsertColumn(4, m_column_labels[4], wxLIST_FORMAT_LEFT, 55);
        InsertColumn(5, m_column_labels[5], wxLIST_FORMAT_RIGHT, 90);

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

    void BookListCtrl::set_column_shares(const std::array<int, 6>& shares)
    {
        m_column_shares = normalize_column_shares(shares);
        schedule_column_layout();
    }

    void BookListCtrl::reset_column_shares()
    {
        m_column_shares = default_column_shares;
        update_column_widths();
        if (m_on_shares_changed)
        {
            m_on_shares_changed(m_column_shares);
        }
    }

    void BookListCtrl::set_on_shares_changed(std::function<void(const std::array<int, 6>&)> callback)
    {
        m_on_shares_changed = std::move(callback);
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
            if (m_updating_columns)
            {
                return;
            }
            std::array<int, 6> widths{};
            int                total = 0;
            for (int col = 0; col < 6; ++col)
            {
                widths[static_cast<size_t>(col)] = std::max(FromDIP(24), GetColumnWidth(col));
                total += widths[static_cast<size_t>(col)];
            }
            if (total <= 0)
            {
                return;
            }
            m_column_shares = normalize_column_shares(widths);
            if (m_on_shares_changed)
            {
                m_on_shares_changed(m_column_shares);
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
                // does not cover the right-aligned Size column.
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

        m_updating_columns = true;
        int used           = 0;

        for (size_t column = 0; column + 1 < m_column_shares.size(); ++column)
        {
            const int column_width = std::max(FromDIP(24), width * m_column_shares[column] / column_shares_total);
            used += column_width;
            set_column_width(static_cast<int>(column), column_width);
        }

        // The last column takes the remaining viewport width without overflowing.
        set_column_width(static_cast<int>(m_column_shares.size()) - 1, std::max(FromDIP(36), width - used));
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
        const int active = static_cast<int>(spec.column);

        for (int i = 0; i < static_cast<int>(m_column_labels.size()); ++i)
        {
            wxListItem item;
            item.SetMask(wxLIST_MASK_TEXT);

            if (i == active)
            {
                item.SetText(m_column_labels[static_cast<size_t>(i)] + (spec.ascending ? wxString::FromUTF8(" ▲") : wxString::FromUTF8(" ▼")));
            }
            else
            {
                item.SetText(m_column_labels[static_cast<size_t>(i)]);
            }

            SetColumn(i, item);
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

        if (!book)
        {
            return {};
        }

        switch (column)
        {
        case 0:
            return format_authors(*book, true);
        case 1:
            return from_utf8(book->title);
        case 2:
            return format_series(*book);
        case 3:
            return format_year(*book);
        case 4:
            return from_utf8(book->lang);
        case 5:
            return format_size(book->file.size);
        default:
            return {};
        }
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
