#pragma once

#include "pch.hpp"

#include "catalog_facets.hpp"
#include "ui/Theme.hpp"

#include <wx/listctrl.h>
#include <wx/simplebook.h>
#include <wx/treectrl.h>

#include <memory>
#include <string>
#include <vector>

wxDECLARE_EVENT(EVT_FACET_ACTIVATED, wxCommandEvent);
wxDECLARE_EVENT(EVT_FACET_TAB_NEEDED, wxCommandEvent);

namespace ui
{
    enum class sidebar_tab : int
    {
        genres     = 0,
        authors    = 1,
        series     = 2,
        my_library = 3,
        more       = 4,
    };

    class FacetSidebar : public wxPanel
    {
    public:
        explicit FacetSidebar(wxWindow* parent, wxWindowID id = wxID_ANY);

        void apply_theme(const theme_palette& palette);
        void clear();

        void set_low_cardinality(std::shared_ptr<const litrealm::low_cardinality_facets> facets);
        void set_user_library(const litrealm::user_library_facets& facets);
        void set_authors(std::shared_ptr<const std::vector<litrealm::facet_count_entry>> authors);
        void set_series(std::shared_ptr<const std::vector<litrealm::facet_count_entry>> series);
        void mark_high_cardinality_stale();

        [[nodiscard]] sidebar_tab current_tab() const noexcept;

    private:
        class VirtualFacetList;

        void emit_clause(const std::string& clause, litrealm::facet_click_mode mode);
        void show_clause_context_menu(wxWindow* anchor, const std::string& clause);
        void rebuild_genres_tree();
        void rebuild_more_tree();
        void rebuild_my_library_list();
        void on_tab_changed(wxCommandEvent& event);

        static litrealm::facet_click_mode current_click_mode() noexcept;

        theme_palette m_palette{make_theme_palette(false)};

        wxChoice*     m_tabChoice{};
        wxSimplebook* m_book{};

        // Tab 0: Genres
        wxTreeCtrl*                                             m_genresTree{};
        std::shared_ptr<const litrealm::low_cardinality_facets> m_low;

        // Tab 1: Authors (virtual list + mini-filter)
        VirtualFacetList* m_authorsPane{};
        bool              m_authors_loaded{};

        // Tab 2: Series (virtual list + mini-filter)
        VirtualFacetList* m_seriesPane{};
        bool              m_series_loaded{};

        // Tab 3: My Library
        wxListView*                                   m_myLibList{};
        std::vector<std::pair<std::string, wxString>> m_myLibItems; // {clause, display}

        // Tab 4: Languages & Formats
        wxTreeCtrl* m_moreTree{};

        bool m_suppress_tree_select{};
        bool m_suppress_mylib_select{};
    };
}
