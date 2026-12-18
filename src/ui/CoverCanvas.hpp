#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "ui/Theme.hpp"

#include <list>
#include <span>

namespace ui
{
    // Displays a book cover with HiDPI rendering, multi-layer drop shadow, classic iBooks spine
    // highlight/crease, and click-to-zoom full preview. Keeps a small UI-thread decoded wxImage LRU.
    class CoverCanvas : public wxPanel
    {
    public:
        explicit CoverCanvas(wxWindow* parent);

        void apply_theme(const theme_palette& palette);
        bool set_cover(litrealm::book_item::book_id book_id, std::span<const std::byte> bytes);
        void clear();
        void clear_cache();

    private:
        struct decoded_entry
        {
            litrealm::book_item::book_id id{};
            wxImage                      image;
        };

        static constexpr size_t max_decoded_cache = 16;

        wxSize DoGetBestClientSize() const override;
        void   on_paint(wxPaintEvent& event);
        void   on_left_down(wxMouseEvent& event);
        void   on_left_up(wxMouseEvent& event);
        void   on_motion(wxMouseEvent& event);
        void   on_leave(wxMouseEvent& event);
        void   on_capture_lost(wxMouseCaptureLostEvent& event);

        wxRect cover_rect_for(const wxSize& client_size) const;
        void   ensure_scaled_bitmap(const wxSize& logical_cover_size);
        void   show_preview_dialog();

        theme_palette                m_palette{make_theme_palette(false)};
        litrealm::book_item::book_id m_book_id{};
        wxImage                      m_image;
        bool                         m_has_cover{};
        bool                         m_hover_cover{};
        bool                         m_pressed_cover{};

        wxBitmap                     m_scaled_bmp;
        wxSize                       m_scaled_phys_size;
        litrealm::book_item::book_id m_scaled_book_id{};

        std::list<decoded_entry>                                                         m_decoded_lru;
        ankerl::unordered_dense::map<litrealm::book_item::book_id, std::list<decoded_entry>::iterator> m_decoded_map;
    };
}
