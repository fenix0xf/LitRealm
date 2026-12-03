#include "pch.hpp"

#include "ui/BookListCtrl.hpp"

#include "ui/Format.hpp"

namespace
{
    // Column shares in thousandths of the list width; the old fixed widths keep their proportions.
    constexpr std::array<int, 6> column_shares{233, 360, 190, 64, 58, 95};
    constexpr int                total_share = 1000;
}

namespace ui
{
    BookListCtrl::BookListCtrl(wxWindow* parent) :
        wxListView(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_VIRTUAL | wxLC_SINGLE_SEL)
    {
        // The widths here only hold until the first size event; afterwards the columns follow column_shares.
        InsertColumn(0, _("Author"), wxLIST_FORMAT_LEFT, 220);
        InsertColumn(1, _("Title"), wxLIST_FORMAT_LEFT, 340);
        InsertColumn(2, _("Series"), wxLIST_FORMAT_LEFT, 180);
        InsertColumn(3, _("Year"), wxLIST_FORMAT_RIGHT, 60);
        InsertColumn(4, _("Lang"), wxLIST_FORMAT_LEFT, 55);
        InsertColumn(5, _("Size"), wxLIST_FORMAT_RIGHT, 90);

        m_deletedAttr.SetTextColour(wxColour(128, 128, 128));

        Bind(wxEVT_SIZE, &BookListCtrl::on_size, this);
        update_column_widths();
    }

    void BookListCtrl::on_size(wxSizeEvent& event)
    {
        update_column_widths();
        event.Skip();
    }

    void BookListCtrl::update_column_widths()
    {
        const int width = GetClientSize().x;

        if (width <= 0)
        {
            return;
        }

        int used = 0;

        for (size_t column = 0; column + 1 < column_shares.size(); ++column)
        {
            const int column_width = width * column_shares[column] / total_share;
            used += column_width;
            set_column_width(static_cast<int>(column), column_width);
        }

        // The last column takes the rounding remainder, so the columns always fill the client area.
        set_column_width(static_cast<int>(column_shares.size()) - 1, width - used);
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
        Refresh();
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

        if (book && book->is_deleted)
        {
            return &m_deletedAttr;
        }

        return nullptr;
    }
}
