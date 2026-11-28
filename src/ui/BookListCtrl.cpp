#include "pch.hpp"

#include "ui/BookListCtrl.hpp"

#include "ui/Format.hpp"

namespace ui
{
    BookListCtrl::BookListCtrl(wxWindow* parent) :
        wxListView(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_VIRTUAL | wxLC_SINGLE_SEL)
    {
        InsertColumn(0, _("Author"), wxLIST_FORMAT_LEFT, 220);
        InsertColumn(1, _("Title"), wxLIST_FORMAT_LEFT, 340);
        InsertColumn(2, _("Series"), wxLIST_FORMAT_LEFT, 180);
        InsertColumn(3, _("Year"), wxLIST_FORMAT_RIGHT, 60);
        InsertColumn(4, _("Lang"), wxLIST_FORMAT_LEFT, 55);
        InsertColumn(5, _("Size"), wxLIST_FORMAT_RIGHT, 90);

        m_deletedAttr.SetTextColour(wxColour(128, 128, 128));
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
