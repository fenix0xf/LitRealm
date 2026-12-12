#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "ui/BookSort.hpp"

#include <wx/listctrl.h>

namespace ui
{
    class BookListCtrl : public wxListView
    {
    public:
        explicit BookListCtrl(wxWindow* parent);

        void SetBooks(std::vector<const litrealm::book_item*> books);
        void SetSortIndicator(sort_spec spec);
        void ClearSelection();

        [[nodiscard]] const litrealm::book_item*              GetBook(long index) const;
        [[nodiscard]] long                                    GetSelectedBookIndex() const;
        [[nodiscard]] size_t                                  GetSelectedCount() const;
        [[nodiscard]] std::vector<const litrealm::book_item*> GetSelectedBooks() const;

    private:
        wxString OnGetItemText(long item, long column) const override;
        wxItemAttr* OnGetItemAttr(long item) const override;

        void on_size(wxSizeEvent& event);
        void update_column_widths();
        void set_column_width(int column, int width);

        std::array<wxString, 6>                 m_column_labels;
        std::vector<const litrealm::book_item*> m_books;
        mutable wxItemAttr                      m_deletedAttr;
    };
}
