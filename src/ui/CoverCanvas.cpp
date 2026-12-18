#include "pch.hpp"

#include "ui/CoverCanvas.hpp"

#include <wx/dcbuffer.h>
#include <wx/display.h>
#include <wx/graphics.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace ui
{
    namespace
    {
        // Applies antialiased rounded-corner alpha directly onto a physical-resolution wxImage once at cache build.
        void apply_rounded_corners_alpha(wxImage& img, const double radius_px)
        {
            if (!img.IsOk() || radius_px <= 0.5)
            {
                return;
            }
            const int w = img.GetWidth();
            const int h = img.GetHeight();
            if (w <= 2 || h <= 2)
            {
                return;
            }
            if (!img.HasAlpha())
            {
                img.InitAlpha();
            }
            unsigned char* alpha = img.GetAlpha();
            const double   r     = std::min({radius_px, w * 0.5, h * 0.5});
            const int      band  = std::min(static_cast<int>(std::ceil(r)) + 1, std::min(w, h) / 2);

            auto blend_corner = [&](const int px, const int py, const double cx, const double cy)
            {
                const double dx   = (px + 0.5) - cx;
                const double dy   = (py + 0.5) - cy;
                const double dist = std::hypot(dx, dy);
                if (dist <= r - 0.5)
                {
                    return;
                }
                const double coverage = std::clamp((r + 0.5) - dist, 0.0, 1.0);
                unsigned char& a      = alpha[py * w + px];
                a                     = static_cast<unsigned char>(std::lround(a * coverage));
            };

            for (int dy = 0; dy < band; ++dy)
            {
                for (int dx = 0; dx < band; ++dx)
                {
                    blend_corner(dx, dy, r, r);
                    blend_corner(w - 1 - dx, dy, w - r, r);
                    blend_corner(dx, h - 1 - dy, r, h - r);
                    blend_corner(w - 1 - dx, h - 1 - dy, w - r, h - r);
                }
            }
        }

        class CoverPreviewDialog : public wxDialog
        {
        public:
            CoverPreviewDialog(wxWindow* parent, const wxImage& source_image, const theme_palette& palette) :
                wxDialog(parent,
                         wxID_ANY,
                         _("Cover preview"),
                         wxDefaultPosition,
                         wxDefaultSize,
                         wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
                m_image{source_image},
                m_palette{palette}
            {
                SetBackgroundStyle(wxBG_STYLE_PAINT);

                const int    display_idx = std::max(0, wxDisplay::GetFromWindow(parent ? parent : this));
                const wxRect work_area   = wxDisplay(display_idx).GetClientArea();
                const int    max_w       = std::max(FromDIP(260), work_area.GetWidth() * 4 / 5);
                const int    max_h       = std::max(FromDIP(340), work_area.GetHeight() * 4 / 5);
                const int    pad         = FromDIP(24);

                // Compute scale in physical pixels so tiny covers never upscale past 2x physical pixels on HiDPI.
                const wxSize avail_phys = ToPhys(wxSize(std::max(1, max_w - pad * 2), std::max(1, max_h - pad * 2)));
                const double img_w      = std::max(1, m_image.GetWidth());
                const double img_h      = std::max(1, m_image.GetHeight());
                const double phys_scale = std::min({2.0,
                                                    static_cast<double>(avail_phys.x) / img_w,
                                                    static_cast<double>(avail_phys.y) / img_h});
                const wxSize draw_log   = FromPhys(wxSize(std::max(1, static_cast<int>(std::lround(img_w * phys_scale))),
                                                          std::max(1, static_cast<int>(std::lround(img_h * phys_scale)))));
                const int    client_w   = std::max(FromDIP(220), draw_log.x + pad * 2);
                const int    client_h   = std::max(FromDIP(260), draw_log.y + pad * 2);

                SetClientSize(wxSize(client_w, client_h));
                CentreOnParent();

                Bind(wxEVT_PAINT, &CoverPreviewDialog::on_paint, this);
                Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(false); e.Skip(); });
                Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e)
                {
                    m_pressed = true;
                    e.Skip();
                });
                Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&)
                {
                    if (m_pressed)
                    {
                        m_pressed = false;
                        EndModal(wxID_OK);
                    }
                });
                Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent& e)
                {
                    m_pressed = false;
                    e.Skip();
                });
                Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e)
                {
                    if (e.GetKeyCode() == WXK_ESCAPE || e.GetKeyCode() == WXK_SPACE || e.GetKeyCode() == WXK_RETURN)
                    {
                        EndModal(wxID_OK);
                        return;
                    }
                    e.Skip();
                });
            }

        private:
            void on_paint(wxPaintEvent&)
            {
                wxAutoBufferedPaintDC dc{this};
                const wxSize          sz = GetClientSize();
                dc.SetBrush(wxBrush(m_palette.inspector_bg));
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.DrawRectangle(wxRect(wxPoint(0, 0), sz));

                if (!m_image.IsOk() || sz.x <= 8 || sz.y <= 8)
                {
                    return;
                }

                const int    pad        = FromDIP(20);
                const wxSize avail_phys = ToPhys(wxSize(std::max(1, sz.x - pad * 2), std::max(1, sz.y - pad * 2)));
                const double img_w      = std::max(1, m_image.GetWidth());
                const double img_h      = std::max(1, m_image.GetHeight());
                const double phys_scale = std::min({2.0,
                                                    static_cast<double>(avail_phys.x) / img_w,
                                                    static_cast<double>(avail_phys.y) / img_h});
                const wxSize phys(std::max(1, static_cast<int>(std::lround(img_w * phys_scale))),
                                  std::max(1, static_cast<int>(std::lround(img_h * phys_scale))));
                const wxSize draw_log = FromPhys(phys);
                const int    draw_w   = std::max(1, draw_log.x);
                const int    draw_h   = std::max(1, draw_log.y);
                const int    x        = (sz.x - draw_w) / 2;
                const int    y        = (sz.y - draw_h) / 2;

                if (!m_bmp.IsOk() || m_bmp_phys != phys)
                {
                    wxImage scaled = m_image.Scale(phys.x, phys.y, wxIMAGE_QUALITY_HIGH);
                    m_bmp          = wxBitmap(scaled, wxBITMAP_SCREEN_DEPTH, GetContentScaleFactor());
                    m_bmp_phys     = phys;
                }

                std::unique_ptr<wxGraphicsContext> gc{wxGraphicsContext::Create(dc)};
                if (!gc)
                {
                    dc.DrawBitmap(m_bmp, x, y, false);
                    return;
                }

                // Multi-layer soft drop shadow.
                const double radius = FromDIP(3);
                for (int i = 4; i >= 1; --i)
                {
                    const int spread = FromDIP(i * 2);
                    const int dy     = FromDIP(i * 2);
                    const int alpha  = m_palette.is_dark ? (32 - i * 5) : (22 - i * 4);
                    gc->SetBrush(wxBrush(wxColour(0, 0, 0, static_cast<unsigned char>(std::max(4, alpha)))));
                    gc->SetPen(*wxTRANSPARENT_PEN);
                    gc->DrawRoundedRectangle(x - spread / 2.0, y + dy - spread / 4.0, draw_w + spread, draw_h + spread / 2.0, radius + i);
                }

                gc->DrawBitmap(m_bmp, x, y, draw_w, draw_h);

                // Subtle hairline frame.
                gc->SetBrush(*wxTRANSPARENT_BRUSH);
                gc->SetPen(wxPen(wxColour(255, 255, 255, m_palette.is_dark ? 45 : 80), 1));
                gc->DrawRectangle(x + 0.5, y + 0.5, draw_w - 1.0, draw_h - 1.0);
            }

            wxImage       m_image;
            theme_palette m_palette;
            wxBitmap      m_bmp;
            wxSize        m_bmp_phys;
            bool          m_pressed{};
        };
    }

    CoverCanvas::CoverCanvas(wxWindow* parent) :
        wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetMinSize(DoGetBestClientSize());

        Bind(wxEVT_PAINT, &CoverCanvas::on_paint, this);
        Bind(wxEVT_LEFT_DOWN, &CoverCanvas::on_left_down, this);
        Bind(wxEVT_LEFT_UP, &CoverCanvas::on_left_up, this);
        Bind(wxEVT_MOTION, &CoverCanvas::on_motion, this);
        Bind(wxEVT_LEAVE_WINDOW, &CoverCanvas::on_leave, this);
        Bind(wxEVT_MOUSE_CAPTURE_LOST, &CoverCanvas::on_capture_lost, this);
        Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(false); e.Skip(); });
    }

    wxSize CoverCanvas::DoGetBestClientSize() const
    {
        return FromDIP(wxSize(108, 156));
    }

    void CoverCanvas::apply_theme(const theme_palette& palette)
    {
        m_palette = palette;
        SetBackgroundColour(palette.inspector_bg);
        Refresh(false);
    }

    bool CoverCanvas::set_cover(const litrealm::book_item::book_id book_id, const std::span<const std::byte> bytes)
    {
        if (const auto it = m_decoded_map.find(book_id); it != m_decoded_map.end())
        {
            m_decoded_lru.splice(m_decoded_lru.begin(), m_decoded_lru, it->second);
            m_book_id   = book_id;
            m_image     = it->second->image;
            m_has_cover = m_image.IsOk();
            Refresh(false);
            return m_has_cover;
        }

        if (bytes.empty())
        {
            clear();
            return false;
        }

        wxImage decoded;
        {
            wxLogNull           no_log;
            wxMemoryInputStream stream{bytes.data(), bytes.size()};
            decoded.LoadFile(stream, wxBITMAP_TYPE_ANY);
        }

        if (!decoded.IsOk())
        {
            clear();
            return false;
        }

        while (m_decoded_lru.size() >= max_decoded_cache)
        {
            m_decoded_map.erase(m_decoded_lru.back().id);
            m_decoded_lru.pop_back();
        }
        m_decoded_lru.push_front(decoded_entry{.id = book_id, .image = decoded});
        m_decoded_map.emplace(book_id, m_decoded_lru.begin());

        m_book_id   = book_id;
        m_image     = std::move(decoded);
        m_has_cover = true;
        Refresh(false);
        return true;
    }

    void CoverCanvas::clear()
    {
        m_book_id       = 0;
        m_image         = wxImage{};
        m_has_cover     = false;
        m_hover_cover   = false;
        m_pressed_cover = false;
        if (HasCapture())
        {
            ReleaseMouse();
        }
        SetCursor(wxNullCursor);
        SetToolTip(wxEmptyString);
        Refresh(false);
    }

    void CoverCanvas::clear_cache()
    {
        m_decoded_lru.clear();
        m_decoded_map.clear();
        m_scaled_bmp       = wxBitmap{};
        m_scaled_phys_size = wxSize{};
        m_scaled_book_id   = 0;
        clear();
    }

    wxRect CoverCanvas::cover_rect_for(const wxSize& client_size) const
    {
        if (!m_has_cover || !m_image.IsOk())
        {
            return {};
        }

        const int pad_x   = FromDIP(6);
        const int pad_top = FromDIP(4);
        const int pad_bot = FromDIP(10);
        const int max_w   = std::max(1, client_size.x - pad_x * 2);
        const int max_h   = std::max(1, client_size.y - pad_top - pad_bot);

        const double iw    = std::max(1, m_image.GetWidth());
        const double ih    = std::max(1, m_image.GetHeight());
        const double scale = std::min(static_cast<double>(max_w) / iw, static_cast<double>(max_h) / ih);
        const int    w     = std::max(1, static_cast<int>(iw * scale));
        const int    h     = std::max(1, static_cast<int>(ih * scale));
        const int    x     = (client_size.x - w) / 2;
        const int    y     = pad_top + (max_h - h) / 2;
        return wxRect(x, y, w, h);
    }

    void CoverCanvas::ensure_scaled_bitmap(const wxSize& logical_cover_size)
    {
        const wxSize phys = ToPhys(logical_cover_size);
        if (m_scaled_bmp.IsOk() && m_scaled_book_id == m_book_id && m_scaled_phys_size == phys)
        {
            return;
        }

        wxImage scaled = m_image.Scale(std::max(1, phys.x), std::max(1, phys.y), wxIMAGE_QUALITY_HIGH);
        apply_rounded_corners_alpha(scaled, static_cast<double>(ToPhys(FromDIP(2))));
        m_scaled_bmp       = wxBitmap(scaled, wxBITMAP_SCREEN_DEPTH, GetContentScaleFactor());
        m_scaled_phys_size = phys;
        m_scaled_book_id   = m_book_id;
    }

    void CoverCanvas::on_paint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC dc{this};
        const wxSize          sz = GetClientSize();
        dc.SetBrush(wxBrush(m_palette.inspector_bg));
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.DrawRectangle(wxRect(wxPoint(0, 0), sz));

        const wxRect rect = cover_rect_for(sz);
        if (rect.IsEmpty())
        {
            return;
        }

        ensure_scaled_bitmap(rect.GetSize());

        std::unique_ptr<wxGraphicsContext> gc{wxGraphicsContext::Create(dc)};
        if (!gc)
        {
            dc.DrawBitmap(m_scaled_bmp, rect.x, rect.y, false);
            return;
        }

        const double radius = FromDIP(2);

        // Multi-layer soft physical drop shadow (Variant A).
        for (int layer = 4; layer >= 1; --layer)
        {
            const double spread = FromDIP(layer * 2);
            const double dy     = FromDIP(layer + 1);
            const int    alpha  = m_palette.is_dark ? (48 - layer * 9) : (30 - layer * 6);
            gc->SetBrush(wxBrush(wxColour(0, 0, 0, static_cast<unsigned char>(std::max(5, alpha)))));
            gc->SetPen(*wxTRANSPARENT_PEN);
            gc->DrawRoundedRectangle(rect.x - spread * 0.45,
                                     rect.y + dy - spread * 0.2,
                                     rect.width + spread * 0.9,
                                     rect.height + spread * 0.4,
                                     radius + layer * 0.5);
        }

        // Cover artwork (already antialiased to rounded corners in ensure_scaled_bitmap()).
        gc->DrawBitmap(m_scaled_bmp, rect.x, rect.y, rect.width, rect.height);

        // Classic iBooks left spine highlight + crease shadow (~14% of cover width).
        const double spine_w = std::max<double>(FromDIP(10), rect.width * 0.14);
        wxGraphicsGradientStops stops(wxColour(255, 255, 255, 76), wxColour(0, 0, 0, 0));
        stops.Add(wxColour(255, 255, 255, 16), 0.25f);
        stops.Add(wxColour(0, 0, 0, 88), 0.48f);
        stops.Add(wxColour(255, 255, 255, 58), 0.65f);
        stops.Add(wxColour(0, 0, 0, 0), 1.0f);

        gc->SetBrush(gc->CreateLinearGradientBrush(rect.x, rect.y, rect.x + spine_w, rect.y, stops));
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->DrawRoundedRectangle(rect.x, rect.y, spine_w, rect.height, radius);

        // Subtle inner specular rim.
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
        gc->SetPen(wxPen(wxColour(255, 255, 255, m_hover_cover ? 115 : 55), 1));
        gc->DrawRoundedRectangle(rect.x + 0.5, rect.y + 0.5, rect.width - 1.0, rect.height - 1.0, radius);
    }

    void CoverCanvas::on_motion(wxMouseEvent& event)
    {
        const bool over = cover_rect_for(GetClientSize()).Contains(event.GetPosition());
        if (over != m_hover_cover)
        {
            m_hover_cover = over;
            SetCursor(over ? wxCursor(wxCURSOR_HAND) : wxNullCursor);
            SetToolTip(over ? _("Click to view full cover") : wxString{});
            Refresh(false);
        }
        event.Skip();
    }

    void CoverCanvas::on_leave(wxMouseEvent& event)
    {
        if (m_hover_cover)
        {
            m_hover_cover = false;
            SetCursor(wxNullCursor);
            Refresh(false);
        }
        event.Skip();
    }

    void CoverCanvas::on_left_down(wxMouseEvent& event)
    {
        if (m_has_cover && cover_rect_for(GetClientSize()).Contains(event.GetPosition()))
        {
            m_pressed_cover = true;
            if (!HasCapture())
            {
                CaptureMouse();
            }
        }
        event.Skip();
    }

    void CoverCanvas::on_left_up(wxMouseEvent& event)
    {
        const bool was_pressed = m_pressed_cover;
        m_pressed_cover        = false;
        if (HasCapture())
        {
            ReleaseMouse();
        }
        if (was_pressed && m_has_cover && cover_rect_for(GetClientSize()).Contains(event.GetPosition()))
        {
            show_preview_dialog();
        }
        event.Skip();
    }

    void CoverCanvas::on_capture_lost(wxMouseCaptureLostEvent&)
    {
        m_pressed_cover = false;
    }

    void CoverCanvas::show_preview_dialog()
    {
        if (!m_has_cover || !m_image.IsOk())
        {
            return;
        }
        CoverPreviewDialog dlg{wxGetTopLevelParent(this), m_image, m_palette};
        dlg.ShowModal();
    }
}
