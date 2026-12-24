#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "ui/BookSort.hpp"
#include "ui/Theme.hpp"

#include <wx/listctrl.h>

#include <array>
#include <functional>
#include <optional>
#include <vector>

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

        void set_visible_columns(std::vector<sort_column> columns);
        [[nodiscard]] const std::vector<sort_column>& visible_columns() const noexcept { return m_visible_columns; }
        [[nodiscard]] std::optional<sort_column>      column_at(int visual_col) const noexcept;
        [[nodiscard]] wxString                        column_label(sort_column column) const;

        void set_all_column_shares(const std::array<int, sort_column_count>& shares);
        void reset_columns();
        void set_on_columns_changed(
            std::function<void(const std::vector<sort_column>&, const std::array<int, sort_column_count>&)> callback);

        [[nodiscard]] const litrealm::book_item*              GetBook(long index) const;
        [[nodiscard]] long                                    GetSelectedBookIndex() const;
        [[nodiscard]] size_t                                  GetSelectedCount() const;
        [[nodiscard]] std::vector<const litrealm::book_item*> GetSelectedBooks() const;

        [[nodiscard]] static std::vector<sort_column> default_visible_columns();

    private:
        wxString    OnGetItemText(long item, long column) const override;
        wxItemAttr* OnGetItemAttr(long item) const override;

        void on_size(wxSizeEvent& event);
        void on_col_end_drag(wxListEvent& event);
        void rebuild_columns();
        void schedule_column_layout();
        void update_column_widths();
        void set_column_width(int column, int width);

        std::array<wxString, sort_column_count> m_column_labels;
        std::vector<sort_column>                m_visible_columns;
        std::array<int, sort_column_count>      m_all_shares{default_all_column_shares};
        sort_spec                               m_sort_spec{};
        std::function<void(const std::vector<sort_column>&, const std::array<int, sort_column_count>&)>
                                                m_on_columns_changed;
        std::vector<const litrealm::book_item*> m_books;

        mutable wxItemAttr m_evenAttr;
        mutable wxItemAttr m_oddAttr;
        mutable wxItemAttr m_deletedEvenAttr;
        mutable wxItemAttr m_deletedOddAttr;

        bool m_layout_pending{};
        bool m_updating_columns{};
    };
}
