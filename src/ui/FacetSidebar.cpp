#include "pch.hpp"

#include "ui/FacetSidebar.hpp"

#include "ui/Format.hpp"
#include "ui/Genres.hpp"

#include <wx/menu.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/timer.h>

#include <algorithm>
#include <numeric>

wxDEFINE_EVENT(EVT_FACET_ACTIVATED, wxCommandEvent);
wxDEFINE_EVENT(EVT_FACET_TAB_NEEDED, wxCommandEvent);

namespace ui
{
    namespace
    {
        class FacetTreeData : public wxTreeItemData
        {
        public:
            std::string clause;
            bool        is_group{};

            FacetTreeData(std::string c, const bool grp = false) : clause{std::move(c)}, is_group{grp} {}
        };

        enum
        {
            ID_CTX_FACET_FILTER = wxID_HIGHEST + 1,
            ID_CTX_FACET_APPEND,
            ID_CTX_FACET_EXCLUDE,
        };
    }

    // Virtual list + instant mini-filter + sort toggle for high-cardinality facets (Authors / Series).
    class FacetSidebar::VirtualFacetList : public wxPanel
    {
    public:
        VirtualFacetList(wxWindow* parent, std::string op_prefix, FacetSidebar* owner) :
            wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE),
            m_prefix{std::move(op_prefix)},
            m_owner{owner}
        {
            auto* root = new wxBoxSizer(wxVERTICAL);

            auto* top = new wxBoxSizer(wxHORIZONTAL);
            m_filter  = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxBORDER_SIMPLE);
            m_filter->SetHint(_("Filter..."));

            wxArrayString sort_opts;
            sort_opts.Add(_("Count"));
            sort_opts.Add(_("A-Z"));
            m_sort = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, sort_opts);
            m_sort->SetSelection(0);

            top->Add(m_filter, 1, wxEXPAND | wxRIGHT, FromDIP(4));
            top->Add(m_sort, 0, wxALIGN_CENTER_VERTICAL);
            root->Add(top, 0, wxEXPAND | wxALL, FromDIP(4));

            m_status = new wxStaticText(this, wxID_ANY, wxEmptyString);
            m_status->Hide();
            root->Add(m_status, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(6));

            m_list = new InnerList(this);
            m_list->InsertColumn(0, wxEmptyString, wxLIST_FORMAT_LEFT, FromDIP(160));
            root->Add(m_list, 1, wxEXPAND);

            SetSizer(root);

            m_filter_timer.SetOwner(this);
            Bind(wxEVT_TIMER, [this](wxTimerEvent&) { rebuild_view(); }, m_filter_timer.GetId());
            m_filter->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { m_filter_timer.StartOnce(120); });
            m_sort->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
            {
                m_filter_timer.Stop();
                rebuild_view();
            });
            m_list->Bind(wxEVT_SIZE, [this](wxSizeEvent& e)
            {
                const int w = std::max(FromDIP(60), m_list->GetClientSize().x - FromDIP(4));
                m_list->SetColumnWidth(0, w);
                e.Skip();
            });
            m_list->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent& e)
            {
                if (m_suppress_select) return;
                const long idx = e.GetIndex();
                if (idx >= 0 && static_cast<size_t>(idx) < m_indices.size() && m_entries)
                {
                    const auto& entry = (*m_entries)[m_indices[static_cast<size_t>(idx)]];
                    m_owner->emit_clause(m_prefix + litrealm::quote_query_value(entry.display),
                                         FacetSidebar::current_click_mode());
                    // Clear selection on the next tick so re-clicking the same item fires again.
                    CallAfter([this, idx]
                    {
                        if (idx >= 0 && idx < m_list->GetItemCount())
                        {
                            m_suppress_select = true;
                            m_list->Select(idx, false);
                            m_suppress_select = false;
                        }
                    });
                }
            });
            m_list->Bind(wxEVT_LIST_ITEM_RIGHT_CLICK, [this](wxListEvent& e)
            {
                const long idx = e.GetIndex();
                if (idx >= 0 && static_cast<size_t>(idx) < m_indices.size() && m_entries)
                {
                    const auto& entry = (*m_entries)[m_indices[static_cast<size_t>(idx)]];
                    m_owner->show_clause_context_menu(m_list, m_prefix + litrealm::quote_query_value(entry.display));
                }
            });
        }

        void apply_theme(const theme_palette& palette)
        {
            SetBackgroundColour(palette.inspector_bg);
            m_status->SetForegroundColour(palette.inspector_muted);
            m_list->apply_theme(palette);
            Refresh(false);
        }

        ~VirtualFacetList() override
        {
            m_filter_timer.Stop();
        }

        void set_loading(const wxString& msg)
        {
            m_filter_timer.Stop();
            m_entries.reset();
            m_alpha_order.clear();
            m_indices.clear();
            m_suppress_select = true;
            m_list->SetItemCount(0);
            m_suppress_select = false;
            m_status->SetLabel(msg);
            m_status->Show(!msg.empty());
            Layout();
        }

        void set_entries(std::shared_ptr<const std::vector<litrealm::facet_count_entry>> entries)
        {
            m_filter_timer.Stop();
            m_entries = std::move(entries);
            m_alpha_order.clear();
            if (m_entries && !m_entries->empty())
            {
                m_alpha_order.resize(m_entries->size());
                std::iota(m_alpha_order.begin(), m_alpha_order.end(), size_t{0});
                std::ranges::sort(m_alpha_order, [&](const size_t a, const size_t b)
                {
                    return (*m_entries)[a].key < (*m_entries)[b].key;
                });
            }
            m_status->Hide();
            rebuild_view();
            Layout();
        }

        void clear()
        {
            m_filter->ChangeValue(wxEmptyString);
            set_loading(wxEmptyString);
        }

    private:
        class InnerList : public wxListView
        {
        public:
            explicit InnerList(VirtualFacetList* owner) :
                wxListView(owner,
                           wxID_ANY,
                           wxDefaultPosition,
                           wxDefaultSize,
                           wxLC_REPORT | wxLC_VIRTUAL | wxLC_NO_HEADER | wxLC_SINGLE_SEL | wxBORDER_NONE),
                m_owner{owner}
            {
            }

            void apply_theme(const theme_palette& palette)
            {
                SetBackgroundColour(palette.list_bg);
                SetForegroundColour(palette.list_text);
#ifdef __WXGTK__
                if (wxWindow* target = GetTargetWindow(); target && target != this)
                {
                    target->SetBackgroundColour(palette.list_bg);
                    target->SetForegroundColour(palette.list_text);
                    target->Refresh();
                }
#endif
                m_attr.SetBackgroundColour(palette.list_bg);
                m_attr.SetTextColour(palette.list_text);
                Refresh();
            }

            wxString OnGetItemText(const long item, long) const override
            {
                return m_owner->item_text(item);
            }

            wxItemAttr* OnGetItemAttr(long) const override
            {
                return &m_attr;
            }

        private:
            VirtualFacetList*  m_owner{};
            mutable wxItemAttr m_attr;
        };

        wxString item_text(const long row) const
        {
            if (!m_entries || row < 0 || static_cast<size_t>(row) >= m_indices.size())
            {
                return {};
            }
            const auto& e = (*m_entries)[m_indices[static_cast<size_t>(row)]];
            return wxString::Format("%s (%s)", from_utf8(e.display), format_count(e.count));
        }

        void rebuild_view()
        {
            m_indices.clear();
            if (!m_entries)
            {
                m_list->SetItemCount(0);
                return;
            }

            const std::string needle   = litrealm::book_index::normalize(m_filter->GetValue().ToStdString(wxConvUTF8));
            const bool        by_alpha = (m_sort->GetSelection() == 1);
            m_indices.reserve(m_entries->size());

            if (by_alpha)
            {
                for (const size_t idx : m_alpha_order)
                {
                    if (needle.empty() || (*m_entries)[idx].key.find(needle) != std::string::npos)
                    {
                        m_indices.push_back(idx);
                    }
                }
            }
            else
            {
                for (size_t i = 0; i < m_entries->size(); ++i)
                {
                    if (needle.empty() || (*m_entries)[i].key.find(needle) != std::string::npos)
                    {
                        m_indices.push_back(i);
                    }
                }
            }

            m_suppress_select = true;
            m_list->SetItemCount(static_cast<long>(m_indices.size()));
            m_list->Refresh();
            m_suppress_select = false;
        }

        std::string                                                    m_prefix;
        FacetSidebar*                                                  m_owner{};
        wxTextCtrl*                                                    m_filter{};
        wxChoice*                                                      m_sort{};
        wxStaticText*                                                  m_status{};
        InnerList*                                                     m_list{};
        wxTimer                                                        m_filter_timer;
        std::shared_ptr<const std::vector<litrealm::facet_count_entry>> m_entries;
        std::vector<size_t>                                            m_alpha_order;
        std::vector<size_t>                                            m_indices;
        bool                                                           m_suppress_select{};
    };

    FacetSidebar::FacetSidebar(wxWindow* parent, const wxWindowID id) :
        wxPanel(parent, id, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
    {
        auto* root = new wxBoxSizer(wxVERTICAL);

        wxArrayString tabs;
        tabs.Add(_("Genres"));
        tabs.Add(_("Authors"));
        tabs.Add(_("Series"));
        tabs.Add(_("My Library"));
        tabs.Add(_("Languages & Formats"));

        m_tabChoice = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, tabs);
        m_tabChoice->SetSelection(0);
        root->Add(m_tabChoice, 0, wxEXPAND | wxALL, FromDIP(4));

        m_book = new wxSimplebook(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);

        // 0. Genres tree
        m_genresTree = new wxTreeCtrl(m_book,
                                      wxID_ANY,
                                      wxDefaultPosition,
                                      wxDefaultSize,
                                      wxTR_HIDE_ROOT | wxTR_HAS_BUTTONS | wxTR_NO_LINES | wxBORDER_NONE);
        m_book->AddPage(m_genresTree, wxEmptyString);

        // 1. Authors virtual list
        m_authorsPane = new VirtualFacetList(m_book, "author:", this);
        m_book->AddPage(m_authorsPane, wxEmptyString);

        // 2. Series virtual list
        m_seriesPane = new VirtualFacetList(m_book, "series:", this);
        m_book->AddPage(m_seriesPane, wxEmptyString);

        // 3. My Library list
        m_myLibList = new wxListView(m_book,
                                     wxID_ANY,
                                     wxDefaultPosition,
                                     wxDefaultSize,
                                     wxLC_REPORT | wxLC_NO_HEADER | wxLC_SINGLE_SEL | wxBORDER_NONE);
        m_myLibList->InsertColumn(0, wxEmptyString, wxLIST_FORMAT_LEFT, FromDIP(160));
        m_book->AddPage(m_myLibList, wxEmptyString);

        // 4. Languages & Formats tree
        m_moreTree = new wxTreeCtrl(m_book,
                                    wxID_ANY,
                                    wxDefaultPosition,
                                    wxDefaultSize,
                                    wxTR_HIDE_ROOT | wxTR_HAS_BUTTONS | wxTR_NO_LINES | wxBORDER_NONE);
        m_book->AddPage(m_moreTree, wxEmptyString);

        root->Add(m_book, 1, wxEXPAND);
        SetSizer(root);

        m_tabChoice->Bind(wxEVT_CHOICE, &FacetSidebar::on_tab_changed, this);

        m_genresTree->Bind(wxEVT_TREE_SEL_CHANGED, [this](wxTreeEvent& e)
        {
            if (m_suppress_tree_select) return;
            const auto item = e.GetItem();
            const auto* data = item.IsOk() ? dynamic_cast<const FacetTreeData*>(m_genresTree->GetItemData(item)) : nullptr;
            if (!data || data->clause.empty()) return;
            const auto mode = current_click_mode();
            if (data->is_group)
            {
                if (mode != litrealm::facet_click_mode::replace)
                {
                    emit_clause(data->clause, mode);
                }
                else
                {
                    if (m_genresTree->IsExpanded(item)) m_genresTree->Collapse(item);
                    else m_genresTree->Expand(item);
                }
            }
            else
            {
                emit_clause(data->clause, mode);
            }
            CallAfter([this]
            {
                m_suppress_tree_select = true;
                m_genresTree->UnselectAll();
                m_suppress_tree_select = false;
            });
        });
        m_genresTree->Bind(wxEVT_TREE_ITEM_ACTIVATED, [this](wxTreeEvent& e)
        {
            const auto* data = dynamic_cast<const FacetTreeData*>(m_genresTree->GetItemData(e.GetItem()));
            if (data && !data->clause.empty())
            {
                emit_clause(data->clause, current_click_mode());
            }
        });
        m_genresTree->Bind(wxEVT_TREE_ITEM_RIGHT_CLICK, [this](wxTreeEvent& e)
        {
            const auto* data = dynamic_cast<const FacetTreeData*>(m_genresTree->GetItemData(e.GetItem()));
            if (data && !data->clause.empty())
            {
                show_clause_context_menu(m_genresTree, data->clause);
            }
        });

        m_moreTree->Bind(wxEVT_TREE_SEL_CHANGED, [this](wxTreeEvent& e)
        {
            if (m_suppress_tree_select) return;
            const auto item = e.GetItem();
            const auto* data = item.IsOk() ? dynamic_cast<const FacetTreeData*>(m_moreTree->GetItemData(item)) : nullptr;
            if (data && !data->clause.empty() && !data->is_group)
            {
                emit_clause(data->clause, current_click_mode());
                CallAfter([this]
                {
                    m_suppress_tree_select = true;
                    m_moreTree->UnselectAll();
                    m_suppress_tree_select = false;
                });
            }
        });
        m_moreTree->Bind(wxEVT_TREE_ITEM_RIGHT_CLICK, [this](wxTreeEvent& e)
        {
            const auto* data = dynamic_cast<const FacetTreeData*>(m_moreTree->GetItemData(e.GetItem()));
            if (data && !data->clause.empty() && !data->is_group)
            {
                show_clause_context_menu(m_moreTree, data->clause);
            }
        });

        m_myLibList->Bind(wxEVT_SIZE, [this](wxSizeEvent& e)
        {
            m_myLibList->SetColumnWidth(0, std::max(FromDIP(60), m_myLibList->GetClientSize().x - FromDIP(4)));
            e.Skip();
        });
        m_myLibList->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent& e)
        {
            if (m_suppress_mylib_select) return;
            const long idx = e.GetIndex();
            if (idx >= 0 && static_cast<size_t>(idx) < m_myLibItems.size())
            {
                emit_clause(m_myLibItems[static_cast<size_t>(idx)].first, current_click_mode());
                CallAfter([this, idx]
                {
                    if (idx >= 0 && idx < m_myLibList->GetItemCount())
                    {
                        m_suppress_mylib_select = true;
                        m_myLibList->Select(idx, false);
                        m_suppress_mylib_select = false;
                    }
                });
            }
        });
        m_myLibList->Bind(wxEVT_LIST_ITEM_RIGHT_CLICK, [this](wxListEvent& e)
        {
            const long idx = e.GetIndex();
            if (idx >= 0 && static_cast<size_t>(idx) < m_myLibItems.size())
            {
                show_clause_context_menu(m_myLibList, m_myLibItems[static_cast<size_t>(idx)].first);
            }
        });

        apply_theme(m_palette);
    }

    void FacetSidebar::apply_theme(const theme_palette& palette)
    {
        m_palette = palette;
        SetBackgroundColour(palette.inspector_bg);
        m_book->SetBackgroundColour(palette.inspector_bg);

        m_genresTree->SetBackgroundColour(palette.list_bg);
        m_genresTree->SetForegroundColour(palette.list_text);
        m_moreTree->SetBackgroundColour(palette.list_bg);
        m_moreTree->SetForegroundColour(palette.list_text);
        m_myLibList->SetBackgroundColour(palette.list_bg);
        m_myLibList->SetForegroundColour(palette.list_text);
#ifdef __WXGTK__
        if (wxWindow* target = m_myLibList->GetTargetWindow(); target && target != m_myLibList)
        {
            target->SetBackgroundColour(palette.list_bg);
            target->SetForegroundColour(palette.list_text);
            target->Refresh();
        }
#endif
        m_authorsPane->apply_theme(palette);
        m_seriesPane->apply_theme(palette);
        Refresh(false);
    }

    void FacetSidebar::clear()
    {
        m_low.reset();
        m_genresTree->DeleteAllItems();
        m_moreTree->DeleteAllItems();
        m_myLibList->DeleteAllItems();
        m_myLibItems.clear();
        m_authorsPane->clear();
        m_seriesPane->clear();
        m_authors_loaded = false;
        m_series_loaded  = false;
    }

    void FacetSidebar::mark_high_cardinality_stale()
    {
        m_authors_loaded = false;
        m_series_loaded  = false;
        m_authorsPane->set_loading(_("Loading..."));
        m_seriesPane->set_loading(_("Loading..."));

        if (!IsShown())
        {
            return;
        }
        const auto tab = current_tab();
        if (tab == sidebar_tab::authors || tab == sidebar_tab::series)
        {
            wxCommandEvent ev(EVT_FACET_TAB_NEEDED, GetId());
            ev.SetEventObject(this);
            ev.SetInt(static_cast<int>(tab));
            ProcessWindowEvent(ev);
        }
    }

    void FacetSidebar::set_low_cardinality(std::shared_ptr<const litrealm::low_cardinality_facets> facets)
    {
        m_low = std::move(facets);
        rebuild_genres_tree();
        rebuild_more_tree();
    }

    void FacetSidebar::set_user_library(const litrealm::user_library_facets& facets)
    {
        m_myLibItems.clear();
        m_myLibItems.emplace_back("fav:1", wxString::Format("%s (%s)", _("Favorites"), format_count(facets.favorites)));
        m_myLibItems.emplace_back("status:want", wxString::Format("%s (%s)", _("Want to read"), format_count(facets.want)));
        m_myLibItems.emplace_back("status:reading", wxString::Format("%s (%s)", _("Reading"), format_count(facets.reading)));
        m_myLibItems.emplace_back("status:read", wxString::Format("%s (%s)", _("Read"), format_count(facets.read)));
        m_myLibItems.emplace_back("has:note", wxString::Format("%s (%s)", _("With notes"), format_count(facets.with_notes)));

        for (const auto& s : facets.shelves)
        {
            m_myLibItems.emplace_back(
                "shelf:" + litrealm::quote_query_value(s.key),
                wxString::Format("%s: %s (%s)", _("Shelf"), from_utf8(s.display), format_count(s.count)));
        }
        rebuild_my_library_list();
    }

    void FacetSidebar::set_authors(std::shared_ptr<const std::vector<litrealm::facet_count_entry>> authors)
    {
        m_authors_loaded = true;
        m_authorsPane->set_entries(std::move(authors));
    }

    void FacetSidebar::set_series(std::shared_ptr<const std::vector<litrealm::facet_count_entry>> series)
    {
        m_series_loaded = true;
        m_seriesPane->set_entries(std::move(series));
    }

    sidebar_tab FacetSidebar::current_tab() const noexcept
    {
        const int sel = m_tabChoice ? m_tabChoice->GetSelection() : 0;
        if (sel >= 0 && sel <= 4)
        {
            return static_cast<sidebar_tab>(sel);
        }
        return sidebar_tab::genres;
    }

    void FacetSidebar::on_tab_changed(wxCommandEvent&)
    {
        const auto tab = current_tab();
        m_book->SetSelection(static_cast<size_t>(tab));

        if ((tab == sidebar_tab::authors && !m_authors_loaded) || (tab == sidebar_tab::series && !m_series_loaded))
        {
            if (tab == sidebar_tab::authors) m_authorsPane->set_loading(_("Loading..."));
            else m_seriesPane->set_loading(_("Loading..."));

            wxCommandEvent ev(EVT_FACET_TAB_NEEDED, GetId());
            ev.SetEventObject(this);
            ev.SetInt(static_cast<int>(tab));
            ProcessWindowEvent(ev);
        }
    }

    litrealm::facet_click_mode FacetSidebar::current_click_mode() noexcept
    {
        if (wxGetKeyState(WXK_SHIFT))
        {
            return litrealm::facet_click_mode::append_negate;
        }
        if (wxGetKeyState(WXK_CONTROL))
        {
            return litrealm::facet_click_mode::append_and;
        }
        return litrealm::facet_click_mode::replace;
    }

    void FacetSidebar::emit_clause(const std::string& clause, const litrealm::facet_click_mode mode)
    {
        wxCommandEvent ev(EVT_FACET_ACTIVATED, GetId());
        ev.SetEventObject(this);
        ev.SetString(from_utf8(clause));
        ev.SetInt(static_cast<int>(mode));
        ProcessWindowEvent(ev);
    }

    void FacetSidebar::show_clause_context_menu(wxWindow* anchor, const std::string& clause)
    {
        wxMenu menu;
        menu.Append(ID_CTX_FACET_FILTER, _("Filter by this item"));
        menu.Append(ID_CTX_FACET_APPEND, _("Add to current search (Ctrl+Click)"));
        menu.Append(ID_CTX_FACET_EXCLUDE, _("Exclude from search (Shift+Click)"));

        menu.Bind(wxEVT_MENU, [this, clause](wxCommandEvent& cmd)
        {
            switch (cmd.GetId())
            {
            case ID_CTX_FACET_FILTER:
                emit_clause(clause, litrealm::facet_click_mode::replace);
                break;
            case ID_CTX_FACET_APPEND:
                emit_clause(clause, litrealm::facet_click_mode::append_and);
                break;
            case ID_CTX_FACET_EXCLUDE:
                emit_clause(clause, litrealm::facet_click_mode::append_negate);
                break;
            }
        });

        anchor->PopupMenu(&menu);
    }

    void FacetSidebar::rebuild_genres_tree()
    {
        m_genresTree->Freeze();
        m_genresTree->DeleteAllItems();
        if (m_low)
        {
            const wxTreeItemId root = m_genresTree->AddRoot(wxEmptyString);
            for (const auto& grp : m_low->genre_groups)
            {
                const wxString label = wxString::Format("%s (%s)",
                                                        genre_group_label(grp.group_id),
                                                        format_count(grp.total_count));
                const wxTreeItemId gid = m_genresTree->AppendItem(
                    root,
                    label,
                    -1,
                    -1,
                    new FacetTreeData("genre_group:" + grp.group_id, true));

                for (const auto& sub : grp.subgenres)
                {
                    const wxString sub_lbl = wxString::Format("%s (%s)",
                                                              genre_display_label(sub.key),
                                                              format_count(sub.count));
                    m_genresTree->AppendItem(gid,
                                             sub_lbl,
                                             -1,
                                             -1,
                                             new FacetTreeData("genre:" + sub.key, false));
                }
            }
        }
        m_genresTree->Thaw();
    }

    void FacetSidebar::rebuild_more_tree()
    {
        m_moreTree->Freeze();
        m_moreTree->DeleteAllItems();
        if (m_low)
        {
            const wxTreeItemId root = m_moreTree->AddRoot(wxEmptyString);
            if (!m_low->languages.empty())
            {
                const wxTreeItemId langs = m_moreTree->AppendItem(root, _("Languages"), -1, -1, new FacetTreeData({}, true));
                for (const auto& l : m_low->languages)
                {
                    m_moreTree->AppendItem(langs,
                                           wxString::Format("%s (%s)", from_utf8(l.display), format_count(l.count)),
                                           -1,
                                           -1,
                                           new FacetTreeData("lang:" + l.key, false));
                }
                m_moreTree->Expand(langs);
            }
            if (!m_low->formats.empty())
            {
                const wxTreeItemId fmts = m_moreTree->AppendItem(root, _("Formats"), -1, -1, new FacetTreeData({}, true));
                for (const auto& f : m_low->formats)
                {
                    m_moreTree->AppendItem(fmts,
                                           wxString::Format("%s (%s)", from_utf8(f.display), format_count(f.count)),
                                           -1,
                                           -1,
                                           new FacetTreeData("ext:" + f.key, false));
                }
                m_moreTree->Expand(fmts);
            }
        }
        m_moreTree->Thaw();
    }

    void FacetSidebar::rebuild_my_library_list()
    {
        m_myLibList->Freeze();
        m_myLibList->DeleteAllItems();
        for (size_t i = 0; i < m_myLibItems.size(); ++i)
        {
            m_myLibList->InsertItem(static_cast<long>(i), m_myLibItems[i].second);
        }
        m_myLibList->Thaw();
    }
}
