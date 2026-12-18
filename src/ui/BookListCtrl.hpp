#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "ui/BookSort.hpp"
#include "ui/Theme.hpp"

#include <wx/listctrl.h>

#include <array>
#include <functional>

namespace ui
{
    class BookListCtrl : public wxListView
    {
    public:
        explicit BookListCtrl(wxWindow* parent);

        void apply_theme(const theme_palette& palette);
        void SetBooks(std::vector<const litrealm::book_item*> books);
        void SetSortIndicator(sort_spec spec);
        void ClearSelection();

        void set_column_shares(const std::array<int, 6>& shares);
        void reset_column_shares();
        void set_on_shares_changed(std::function<void(const std::array<int, 6>&)> callback);

        [[nodiscard]] const litrealm::book_item*              GetBook(long index) const;
        [[nodiscard]] long                                    GetSelectedBookIndex() const;
        [[nodiscard]] size_t                                  GetSelectedCount() const;
        [[nodiscard]] std::vector<const litrealm::book_item*> GetSelectedBooks() const;

    private:
        wxString    OnGetItemText(long item, long column) const override;
        wxItemAttr* OnGetItemAttr(long item) const override;

        void on_size(wxSizeEvent& event);
        void on_col_end_drag(wxListEvent& event);
        void schedule_column_layout();
        void update_column_widths();
        void set_column_width(int column, int width);

        std::array<wxString, 6>                        m_column_labels;
        std::array<int, 6>                             m_column_shares{default_column_shares};
        std::function<void(const std::array<int, 6>&)> m_on_shares_changed;
        std::vector<const litrealm::book_item*>        m_books;

        mutable wxItemAttr m_evenAttr;
        mutable wxItemAttr m_oddAttr;
        mutable wxItemAttr m_deletedEvenAttr;
        mutable wxItemAttr m_deletedOddAttr;

        bool m_layout_pending{};
        bool m_updating_columns{};
    };
}
