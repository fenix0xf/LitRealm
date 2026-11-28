#pragma once

#include "pch.hpp"

#include "books_common.hpp"

#include <wx/listctrl.h>

namespace ui
{
    class BookListCtrl : public wxListView
    {
    public:
        explicit BookListCtrl(wxWindow* parent);

        void SetBooks(std::vector<const litrealm::book_item*> books);

        [[nodiscard]] const litrealm::book_item* GetBook(long index) const;
        [[nodiscard]] long                      GetSelectedBookIndex() const;

    private:
        wxString OnGetItemText(long item, long column) const override;
        wxItemAttr* OnGetItemAttr(long item) const override;

        std::vector<const litrealm::book_item*> m_books;
        mutable wxItemAttr                      m_deletedAttr;
    };
}
