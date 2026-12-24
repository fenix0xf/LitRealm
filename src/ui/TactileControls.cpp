#include "pch.hpp"

#include "ui/TactileControls.hpp"

#include "ui/Format.hpp"
#include "ui/Genres.hpp"

#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/srchctrl.h>

#ifdef __WXGTK3__
#include <gtk/gtk.h>
#endif

#include <algorithm>
#include <memory>

wxDEFINE_EVENT(EVT_TACTILE_CLICK, wxCommandEvent);
wxDEFINE_EVENT(EVT_TACTILE_DROPDOWN, wxCommandEvent);
wxDEFINE_EVENT(EVT_SEGMENTED_CHANGE, wxCommandEvent);
wxDEFINE_EVENT(EVT_SEARCH_HELP, wxCommandEvent);
wxDEFINE_EVENT(EVT_SEARCH_HISTORY_MENU, wxCommandEvent);
wxDEFINE_EVENT(EVT_STATUS_FORMAT_CLICK, wxCommandEvent);
wxDEFINE_EVENT(EVT_STATUS_OPDS_CLICK, wxCommandEvent);
wxDEFINE_EVENT(EVT_BANNER_OPEN_FOLDER, wxCommandEvent);
wxDEFINE_EVENT(EVT_BANNER_CANCEL, wxCommandEvent);
wxDEFINE_EVENT(EVT_HERO_LINK_CLICK, wxCommandEvent);

namespace ui
{
    namespace
    {
        wxString ellipsize_text(wxReadOnlyDC& dc, const wxString& text, const int max_width)
        {
            if (max_width <= 0 || text.empty())
            {
                return {};
            }
            if (dc.GetTextExtent(text).x <= max_width)
            {
                return text;
            }
            const wxString ellipsis = wxString::FromUTF8("\xE2\x80\xA6"); // …
            const int      ell_w    = dc.GetTextExtent(ellipsis).x;
            if (ell_w >= max_width)
            {
                return ellipsis;
            }

            size_t lo = 0;
            size_t hi = text.length();
            while (lo < hi)
            {
                const size_t mid = lo + (hi - lo + 1) / 2;
                if (dc.GetTextExtent(text.Left(mid)).x + ell_w <= max_width)
                {
                    lo = mid;
                }
                else
                {
                    hi = mid - 1;
                }
            }
            return text.Left(lo) + ellipsis;
        }

        std::vector<wxString> wrap_lines(wxReadOnlyDC& dc, const wxString& text, const int max_width, const size_t max_lines)
        {
            std::vector<wxString> lines;
            if (text.empty() || max_width <= 0 || max_lines == 0)
            {
                return lines;
            }

            wxString remaining = text;
            remaining.Trim(true);
            remaining.Trim(false);

            while (!remaining.empty() && lines.size() < max_lines)
            {
                if (lines.size() + 1 == max_lines)
                {
                    lines.push_back(ellipsize_text(dc, remaining, max_width));
                    break;
                }

                if (dc.GetTextExtent(remaining).x <= max_width)
                {
                    lines.push_back(remaining);
                    break;
                }

                // Binary search longest fitting prefix, then step back to a word boundary if possible.
                size_t lo = 1;
                size_t hi = remaining.length();
                while (lo < hi)
                {
                    const size_t mid = lo + (hi - lo + 1) / 2;
                    if (dc.GetTextExtent(remaining.Left(mid)).x <= max_width)
                    {
                        lo = mid;
                    }
                    else
                    {
                        hi = mid - 1;
                    }
                }

                size_t split = lo;
                if (split < remaining.length() && remaining[split] != ' ')
                {
                    const size_t last_space = remaining.Left(split).Find(' ', true);
                    if (last_space != wxString::npos && last_space > 0)
                    {
                        split = last_space;
                    }
                }

                wxString line = remaining.Left(split);
                line.Trim(true);
                lines.push_back(line);
                remaining = remaining.Mid(split);
                remaining.Trim(false);
            }

            return lines;
        }

        wxColour blend_mid(const wxColour& top, const wxColour& bottom)
        {
            return wxColour(static_cast<unsigned char>((static_cast<int>(top.Red()) + bottom.Red()) / 2),
                            static_cast<unsigned char>((static_cast<int>(top.Green()) + bottom.Green()) / 2),
                            static_cast<unsigned char>((static_cast<int>(top.Blue()) + bottom.Blue()) / 2));
        }

        void draw_vertical_3stop_gradient(wxGraphicsContext& gc,
                                          const wxRect&      rect,
                                          const wxColour&    top,
                                          const wxColour&    mid,
                                          const wxColour&    bottom,
                                          const double       radius = 0.0)
        {
            wxGraphicsGradientStops stops(top, bottom);
            stops.Add(mid, 0.52f);
            gc.SetBrush(gc.CreateLinearGradientBrush(rect.x, rect.y, rect.x, rect.GetBottom() + 1, stops));
            gc.SetPen(*wxTRANSPARENT_PEN);
            if (radius > 0.0)
            {
                gc.DrawRoundedRectangle(rect.x, rect.y, rect.width, rect.height, radius);
            }
            else
            {
                gc.DrawRectangle(rect.x, rect.y, rect.width, rect.height);
            }
        }

        // Paints the exact parent backdrop behind rounded corners, including UnifiedToolbar's 3-stop gradient slice.
        void paint_control_backdrop(wxGraphicsContext& gc,
                                    const wxWindow*    control,
                                    const wxSize&      sz,
                                    const theme_palette& palette)
        {
            gc.SetPen(*wxTRANSPARENT_PEN);
            if (const auto* tb = dynamic_cast<const UnifiedToolbar*>(control ? control->GetParent() : nullptr))
            {
                const wxPoint pos      = control->GetPosition();
                const int     parent_h = std::max(sz.y, tb->GetClientSize().y);
                wxGraphicsGradientStops stops(palette.toolbar_top, palette.toolbar_bottom);
                stops.Add(palette.toolbar_mid, 0.52f);
                gc.SetBrush(gc.CreateLinearGradientBrush(0, -pos.y, 0, parent_h - pos.y, stops));
            }
            else
            {
                const wxColour bg = (control && control->GetParent()) ? control->GetParent()->GetBackgroundColour()
                                                                      : palette.toolbar_mid;
                gc.SetBrush(wxBrush(bg));
            }
            gc.DrawRectangle(0, 0, sz.x, sz.y);
        }
    }

    // ==================== TactileButton ====================

    TactileButton::TactileButton(wxWindow*                    parent,
                                 const wxWindowID             id,
                                 const wxString&              label,
                                 const std::optional<icon_id> icon,
                                 const bool                   primary,
                                 const bool                   split_dropdown,
                                 const bool                   toolbar_style) :
        wxControl(parent, id, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxWANTS_CHARS),
        m_label{label},
        m_icon{icon},
        m_primary{primary},
        m_split{split_dropdown}
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetLabel(label);
        if (toolbar_style)
        {
            DisableFocusFromKeyboard();
        }
        rebuild_icons();
        InvalidateBestSize();

        Bind(wxEVT_PAINT, &TactileButton::on_paint, this);
        Bind(wxEVT_MOTION, &TactileButton::on_motion, this);
        Bind(wxEVT_LEAVE_WINDOW, &TactileButton::on_leave, this);
        Bind(wxEVT_LEFT_DOWN, &TactileButton::on_left_down, this);
        Bind(wxEVT_LEFT_UP, &TactileButton::on_left_up, this);
        Bind(wxEVT_MOUSE_CAPTURE_LOST, &TactileButton::on_capture_lost, this);
        Bind(wxEVT_KEY_DOWN, &TactileButton::on_key_down, this);
        Bind(wxEVT_SET_FOCUS, &TactileButton::on_focus, this);
        Bind(wxEVT_KILL_FOCUS, &TactileButton::on_focus, this);
    }

    void TactileButton::rebuild_icons()
    {
        const wxColour active_fg   = m_primary ? m_palette.accent_text : m_palette.btn_text;
        const wxColour disabled_fg = m_palette.btn_disabled_text;
        if (m_icon.has_value())
        {
            m_icon_enabled  = make_svg_icon(*m_icon, active_fg, 15);
            m_icon_disabled = make_svg_icon(*m_icon, disabled_fg, 15);
        }
        if (m_split)
        {
            m_dropdown_enabled  = make_svg_icon(icon_id::dropdown, active_fg, 12);
            m_dropdown_disabled = make_svg_icon(icon_id::dropdown, disabled_fg, 12);
        }
    }

    void TactileButton::apply_theme(const theme_palette& palette)
    {
        m_palette = palette;
        rebuild_icons();
        Refresh(false);
    }

    void TactileButton::set_button_label(const wxString& label)
    {
        if (m_label == label)
        {
            return;
        }
        m_label = label;
        SetLabel(label);
        InvalidateBestSize();
        Refresh(false);
    }

    void TactileButton::set_compact(const bool compact)
    {
        if (m_compact == compact)
        {
            return;
        }
        m_compact = compact;
        InvalidateBestSize();
        Refresh(false);
    }

    bool TactileButton::Enable(const bool enable)
    {
        const bool changed = wxControl::Enable(enable);
        if (!enable)
        {
            m_hover   = hit_zone::none;
            m_pressed = hit_zone::none;
            if (HasCapture())
            {
                ReleaseMouse();
            }
        }
        Refresh(false);
        return changed;
    }

    int TactileButton::dropdown_width() const
    {
        return m_split ? FromDIP(20) : 0;
    }

    wxRect TactileButton::dropdown_screen_rect() const
    {
        const wxSize  sz  = GetClientSize();
        const wxPoint pos = ClientToScreen(wxPoint(0, 0));
        return wxRect(pos, sz);
    }

    wxSize TactileButton::DoGetBestClientSize() const
    {
        wxInfoDC dc{const_cast<TactileButton*>(this)};
        wxFont   font = GetFont();
        if (m_primary)
        {
            font.MakeBold();
        }
        dc.SetFont(font);

        const int h          = FromDIP(26);
        const int pad_x      = FromDIP(9);
        const int icon_px    = m_icon.has_value() ? FromDIP(15) : 0;
        const bool show_text = !m_label.empty() && (!m_compact || !m_icon.has_value());
        const int text_w     = show_text ? dc.GetTextExtent(m_label).x : 0;
        const int gap        = (m_icon.has_value() && show_text) ? FromDIP(5) : 0;
        int       w          = pad_x * 2 + icon_px + gap + text_w + dropdown_width();

        if (!show_text && m_icon.has_value() && !m_split)
        {
            w = FromDIP(28);
        }
        return wxSize(w, h);
    }

    TactileButton::hit_zone TactileButton::hit_test(const wxPoint& pt) const
    {
        const wxSize sz = GetClientSize();
        if (!wxRect(wxPoint(0, 0), sz).Contains(pt))
        {
            return hit_zone::none;
        }
        if (m_split && pt.x >= sz.x - dropdown_width())
        {
            return hit_zone::dropdown;
        }
        return hit_zone::main;
    }

    void TactileButton::fire_zone(const hit_zone zone)
    {
        if (!IsEnabled())
        {
            return;
        }
        wxCommandEvent ev(zone == hit_zone::dropdown ? EVT_TACTILE_DROPDOWN : EVT_TACTILE_CLICK, GetId());
        ev.SetEventObject(this);
        ProcessWindowEvent(ev);
    }

    void TactileButton::on_paint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC dc{this};
        const wxSize          sz      = GetClientSize();
        const bool            enabled = IsEnabled();
        if (sz.x <= 2 || sz.y <= 2)
        {
            return;
        }

        // Measure and ellipsize text with dc BEFORE creating wxGraphicsContext (avoids MSW GDI/GDI+ interleaving).
        wxFont font = GetFont();
        if (m_primary)
        {
            font.MakeBold();
        }
        dc.SetFont(font);

        const int      main_w     = sz.x - dropdown_width();
        const int      icon_px    = m_icon.has_value() ? FromDIP(15) : 0;
        const bool     show_text  = !m_label.empty() && (!m_compact || !m_icon.has_value());
        const int      gap        = (m_icon.has_value() && show_text) ? FromDIP(5) : 0;
        const int      max_text_w = std::max(0, main_w - FromDIP(8) - icon_px - gap);
        const wxString shown_lbl  = show_text ? ellipsize_text(dc, m_label, max_text_w) : wxString{};
        const wxSize   text_sz    = !shown_lbl.empty() ? dc.GetTextExtent(shown_lbl) : wxSize(0, 0);

        std::unique_ptr<wxGraphicsContext> gc{wxGraphicsContext::Create(dc)};
        if (!gc)
        {
            const wxColour bg = GetParent() ? GetParent()->GetBackgroundColour() : m_palette.toolbar_mid;
            dc.SetBrush(wxBrush(bg));
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.DrawRectangle(wxRect(wxPoint(0, 0), sz));
            return;
        }

        paint_control_backdrop(*gc, this, sz, m_palette);

        const double radius = FromDIP(5);
        const wxRect r(0, 0, sz.x, sz.y);

        auto draw_cap = [&](const wxRect& part, const bool is_primary, const bool hover, const bool pressed)
        {
            wxColour top    = is_primary ? m_palette.accent_top : m_palette.btn_top;
            wxColour mid    = is_primary ? blend_mid(m_palette.accent_top, m_palette.accent_bottom) : m_palette.btn_mid;
            wxColour bottom = is_primary ? m_palette.accent_bottom : m_palette.btn_bottom;

            if (!enabled)
            {
                top    = m_palette.btn_mid;
                mid    = m_palette.btn_mid;
                bottom = m_palette.btn_bottom;
            }
            else if (pressed)
            {
                top    = is_primary ? m_palette.accent_press_top : m_palette.btn_press_top;
                bottom = is_primary ? m_palette.accent_press_bottom : m_palette.btn_press_bottom;
                mid    = blend_mid(top, bottom);
            }
            else if (hover)
            {
                top    = is_primary ? m_palette.accent_hover_top : m_palette.btn_hover_top;
                bottom = is_primary ? m_palette.accent_hover_bottom : m_palette.btn_hover_bottom;
                mid    = blend_mid(top, bottom);
            }

            draw_vertical_3stop_gradient(*gc, part, top, mid, bottom, radius);
        };

        draw_cap(r,
                 m_primary,
                 m_hover == hit_zone::main,
                 m_pressed == hit_zone::main || (!m_split && m_pressed != hit_zone::none));

        if (m_split && enabled && (m_hover == hit_zone::dropdown || m_pressed == hit_zone::dropdown))
        {
            const int    dw = dropdown_width();
            const wxRect dr(sz.x - dw, 0, dw, sz.y);
            gc->PushState();
            gc->Clip(wxRegion(dr));
            draw_cap(r, m_primary, m_hover == hit_zone::dropdown, m_pressed == hit_zone::dropdown);
            gc->PopState();
        }

        // Top specular highlight line.
        if (enabled && m_pressed == hit_zone::none)
        {
            gc->SetPen(wxPen(m_primary ? wxColour(255, 255, 255, 64) : m_palette.btn_highlight, 1));
            gc->StrokeLine(radius, 1.5, sz.x - radius, 1.5);
        }

        // Split separator.
        if (m_split)
        {
            const int sx = sz.x - dropdown_width();
            gc->SetPen(wxPen(m_primary ? wxColour(255, 255, 255, 70) : m_palette.btn_border, 1));
            gc->StrokeLine(sx + 0.5, 2.0, sx + 0.5, sz.y - 2.0);
        }

        // Outer border (and focus ring).
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
        const wxColour border_col =
            HasFocus() ? m_palette.focus_ring : ((m_primary && enabled) ? m_palette.accent_border : m_palette.btn_border);
        gc->SetPen(wxPen(border_col, HasFocus() ? 1.5 : 1.0));
        gc->DrawRoundedRectangle(0.5, 0.5, sz.x - 1.0, sz.y - 1.0, radius);

        // Foreground icon + text rendered exclusively through wxGraphicsContext.
        const wxColour fg =
            !enabled ? m_palette.btn_disabled_text : (m_primary ? m_palette.accent_text : m_palette.btn_text);
        const int total_w = icon_px + (!shown_lbl.empty() ? (gap + text_sz.x) : 0);
        int       cur_x   = std::max(FromDIP(4), (main_w - total_w) / 2);

        if (m_icon.has_value())
        {
            const wxBitmap bmp = (enabled ? m_icon_enabled : m_icon_disabled).GetBitmapFor(this);
            const int      iy  = (sz.y - icon_px) / 2;
            gc->DrawBitmap(bmp, cur_x, iy, icon_px, icon_px);
            cur_x += icon_px + gap;
        }

        if (!shown_lbl.empty())
        {
            gc->SetFont(font, fg);
            const double ty = (sz.y - text_sz.y) / 2.0;
            gc->DrawText(shown_lbl, cur_x, ty);
        }

        if (m_split)
        {
            const int      dw  = dropdown_width();
            const int      ic  = FromDIP(12);
            const wxBitmap bmp = (enabled ? m_dropdown_enabled : m_dropdown_disabled).GetBitmapFor(this);
            gc->DrawBitmap(bmp, sz.x - dw + (dw - ic) / 2.0, (sz.y - ic) / 2.0, ic, ic);
        }
    }

    void TactileButton::on_motion(wxMouseEvent& event)
    {
        if (!IsEnabled())
        {
            return;
        }
        const hit_zone hz = hit_test(event.GetPosition());
        if (hz != m_hover)
        {
            m_hover = hz;
            Refresh(false);
        }
    }

    void TactileButton::on_leave(wxMouseEvent&)
    {
        if (m_hover != hit_zone::none)
        {
            m_hover = hit_zone::none;
            Refresh(false);
        }
    }

    void TactileButton::on_left_down(wxMouseEvent& event)
    {
        if (!IsEnabled())
        {
            return;
        }
        m_pressed = hit_test(event.GetPosition());
        if (m_pressed != hit_zone::none && !HasCapture())
        {
            CaptureMouse();
        }
        Refresh(false);
    }

    void TactileButton::on_left_up(wxMouseEvent& event)
    {
        const hit_zone was = m_pressed;
        m_pressed          = hit_zone::none;
        if (HasCapture())
        {
            ReleaseMouse();
        }
        const hit_zone now = hit_test(event.GetPosition());
        m_hover            = now;
        Refresh(false);

        if (was != hit_zone::none && now == was)
        {
            fire_zone(was);
        }
    }

    void TactileButton::on_capture_lost(wxMouseCaptureLostEvent&)
    {
        m_pressed = hit_zone::none;
        m_hover   = hit_zone::none;
        Refresh(false);
    }

    void TactileButton::on_key_down(wxKeyEvent& event)
    {
        const int key = event.GetKeyCode();
        if (key == WXK_TAB)
        {
            Navigate(event.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
            return;
        }
        if (key == WXK_SPACE || key == WXK_RETURN)
        {
            fire_zone(hit_zone::main);
            return;
        }
        if (m_split && key == WXK_DOWN)
        {
            fire_zone(hit_zone::dropdown);
            return;
        }
        event.Skip();
    }

    void TactileButton::on_focus(wxFocusEvent& event)
    {
        Refresh(false);
        event.Skip();
    }

    // ==================== SegmentedFilter ====================

    SegmentedFilter::SegmentedFilter(wxWindow* parent, const wxWindowID id) :
        wxControl(parent, id, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxWANTS_CHARS),
        m_labels{_("Active"), _("All"), _("Deleted")}
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        InvalidateBestSize();

        Bind(wxEVT_PAINT, &SegmentedFilter::on_paint, this);
        Bind(wxEVT_MOTION, &SegmentedFilter::on_motion, this);
        Bind(wxEVT_LEAVE_WINDOW, &SegmentedFilter::on_leave, this);
        Bind(wxEVT_LEFT_DOWN, &SegmentedFilter::on_left_down, this);
        Bind(wxEVT_LEFT_UP, &SegmentedFilter::on_left_up, this);
        Bind(wxEVT_MOUSE_CAPTURE_LOST, &SegmentedFilter::on_capture_lost, this);
        Bind(wxEVT_KEY_DOWN, &SegmentedFilter::on_key_down, this);
        Bind(wxEVT_SET_FOCUS, &SegmentedFilter::on_focus, this);
        Bind(wxEVT_KILL_FOCUS, &SegmentedFilter::on_focus, this);
    }

    void SegmentedFilter::apply_theme(const theme_palette& palette)
    {
        m_palette = palette;
        Refresh(false);
    }

    void SegmentedFilter::set_mode(const book_filter_mode mode)
    {
        if (m_mode == mode)
        {
            return;
        }
        m_mode = mode;
        Refresh(false);
    }

    wxSize SegmentedFilter::DoGetBestClientSize() const
    {
        wxInfoDC dc{const_cast<SegmentedFilter*>(this)};
        dc.SetFont(GetFont());
        int total_w = 0;
        const int pad = FromDIP(18);
        for (const auto& lbl : m_labels)
        {
            total_w += dc.GetTextExtent(lbl).x + pad;
        }
        return wxSize(total_w, FromDIP(26));
    }

    int SegmentedFilter::segment_at(const wxPoint& pt) const
    {
        const wxSize sz = GetClientSize();
        if (!wxRect(wxPoint(0, 0), sz).Contains(pt))
        {
            return -1;
        }

        wxInfoDC dc{const_cast<SegmentedFilter*>(this)};
        dc.SetFont(GetFont());
        std::array<int, 3> widths{};
        int                sum = 0;
        const int          pad = FromDIP(18);
        for (size_t i = 0; i < 3; ++i)
        {
            widths[i] = dc.GetTextExtent(m_labels[i]).x + pad;
            sum += widths[i];
        }

        int x = 0;
        for (int i = 0; i < 3; ++i)
        {
            const int w = (i == 2) ? (sz.x - x) : (sum > 0 ? sz.x * widths[static_cast<size_t>(i)] / sum : sz.x / 3);
            if (pt.x >= x && pt.x < x + w)
            {
                return i;
            }
            x += w;
        }
        return -1;
    }

    void SegmentedFilter::select_index(const int index, const bool emit_event)
    {
        const book_filter_mode next =
            index == 1 ? book_filter_mode::all : (index == 2 ? book_filter_mode::deleted : book_filter_mode::active);
        if (next == m_mode)
        {
            return;
        }
        m_mode = next;
        Refresh(false);

        if (emit_event)
        {
            wxCommandEvent ev(EVT_SEGMENTED_CHANGE, GetId());
            ev.SetEventObject(this);
            ev.SetInt(static_cast<int>(m_mode));
            ProcessWindowEvent(ev);
        }
    }

    void SegmentedFilter::on_paint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC dc{this};
        const wxSize          sz = GetClientSize();
        if (sz.x <= 4 || sz.y <= 4)
        {
            return;
        }

        // Pre-measure label sizes with dc BEFORE creating wxGraphicsContext.
        const wxFont font = GetFont();
        dc.SetFont(font);
        std::array<wxSize, 3> label_sizes{};
        std::array<int, 3>    widths{};
        int                   sum = 0;
        const int             pad = FromDIP(18);
        for (size_t i = 0; i < 3; ++i)
        {
            label_sizes[i] = dc.GetTextExtent(m_labels[i]);
            widths[i]      = label_sizes[i].x + pad;
            sum += widths[i];
        }

        std::unique_ptr<wxGraphicsContext> gc{wxGraphicsContext::Create(dc)};
        if (!gc)
        {
            return;
        }

        paint_control_backdrop(*gc, this, sz, m_palette);

        const double radius     = FromDIP(5);
        const int    active_idx = static_cast<int>(m_mode);
        const wxRect full(0, 0, sz.x, sz.y);

        // Draw base unselected beveled capsule.
        draw_vertical_3stop_gradient(*gc, full, m_palette.btn_top, m_palette.btn_mid, m_palette.btn_bottom, radius);

        int x = 0;
        for (int i = 0; i < 3; ++i)
        {
            const int    w = (i == 2) ? (sz.x - x) : (sum > 0 ? sz.x * widths[static_cast<size_t>(i)] / sum : sz.x / 3);
            const wxRect seg(x, 0, w, sz.y);

            if (i == active_idx || i == m_pressed || i == m_hover)
            {
                gc->PushState();
                gc->Clip(wxRegion(seg));
                if (i == active_idx)
                {
                    draw_vertical_3stop_gradient(*gc,
                                                 full,
                                                 m_palette.accent_top,
                                                 blend_mid(m_palette.accent_top, m_palette.accent_bottom),
                                                 m_palette.accent_bottom,
                                                 radius);
                    // Subtle top inset depth for pressed Aqua active segment.
                    gc->SetPen(wxPen(wxColour(0, 0, 0, 46), 1));
                    gc->StrokeLine(x, 1.5, x + w, 1.5);
                }
                else if (i == m_pressed)
                {
                    draw_vertical_3stop_gradient(*gc,
                                                 full,
                                                 m_palette.btn_press_top,
                                                 blend_mid(m_palette.btn_press_top, m_palette.btn_press_bottom),
                                                 m_palette.btn_press_bottom,
                                                 radius);
                }
                else
                {
                    draw_vertical_3stop_gradient(*gc,
                                                 full,
                                                 m_palette.btn_hover_top,
                                                 blend_mid(m_palette.btn_hover_top, m_palette.btn_hover_bottom),
                                                 m_palette.btn_hover_bottom,
                                                 radius);
                }
                gc->PopState();
            }

            if (i > 0)
            {
                gc->SetPen(wxPen(m_palette.btn_border, 1));
                gc->StrokeLine(x + 0.5, 1.0, x + 0.5, sz.y - 1.0);
            }

            const wxSize& tsz = label_sizes[static_cast<size_t>(i)];
            gc->SetFont(font, i == active_idx ? m_palette.accent_text : m_palette.btn_text);
            gc->DrawText(m_labels[static_cast<size_t>(i)], x + (w - tsz.x) / 2.0, (sz.y - tsz.y) / 2.0);

            x += w;
        }

        // Top highlight on inactive segments + outer border.
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
        gc->SetPen(wxPen(HasFocus() ? m_palette.focus_ring : m_palette.btn_border, HasFocus() ? 1.5 : 1.0));
        gc->DrawRoundedRectangle(0.5, 0.5, sz.x - 1.0, sz.y - 1.0, radius);
    }

    void SegmentedFilter::on_motion(wxMouseEvent& event)
    {
        const int idx = segment_at(event.GetPosition());
        if (idx != m_hover)
        {
            m_hover = idx;
            Refresh(false);
        }
    }

    void SegmentedFilter::on_leave(wxMouseEvent&)
    {
        if (m_hover != -1)
        {
            m_hover = -1;
            Refresh(false);
        }
    }

    void SegmentedFilter::on_left_down(wxMouseEvent& event)
    {
        m_pressed = segment_at(event.GetPosition());
        if (m_pressed != -1 && !HasCapture())
        {
            CaptureMouse();
        }
        Refresh(false);
    }

    void SegmentedFilter::on_left_up(wxMouseEvent& event)
    {
        const int was = m_pressed;
        m_pressed     = -1;
        if (HasCapture())
        {
            ReleaseMouse();
        }
        const int now = segment_at(event.GetPosition());
        m_hover       = now;
        if (was != -1 && now == was)
        {
            select_index(was, true);
        }
        else
        {
            Refresh(false);
        }
    }

    void SegmentedFilter::on_capture_lost(wxMouseCaptureLostEvent&)
    {
        m_pressed = -1;
        m_hover   = -1;
        Refresh(false);
    }

    void SegmentedFilter::on_key_down(wxKeyEvent& event)
    {
        const int key = event.GetKeyCode();
        if (key == WXK_TAB)
        {
            // Explicit Tab forwarding required when wxWANTS_CHARS is set on MSW.
            Navigate(event.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
            return;
        }
        if (key == WXK_LEFT)
        {
            select_index(std::max(0, static_cast<int>(m_mode) - 1), true);
            return;
        }
        if (key == WXK_RIGHT)
        {
            select_index(std::min(2, static_cast<int>(m_mode) + 1), true);
            return;
        }
        event.Skip();
    }

    void SegmentedFilter::on_focus(wxFocusEvent& event)
    {
        Refresh(false);
        event.Skip();
    }

    // ==================== RecessedSearchBox ====================

    RecessedSearchBox::RecessedSearchBox(wxWindow* parent, const wxWindowID id) :
        wxPanel(parent, id, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxTAB_TRAVERSAL)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);

        m_text = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxTE_PROCESS_ENTER);
        m_text->SetHint(_("Search author, title, series..."));

        m_text->Bind(wxEVT_TEXT, [this](wxCommandEvent&)
        {
            const bool now_has = !m_text->IsEmpty();
            if (now_has != m_has_text)
            {
                m_has_text = now_has;
                sync_hover_after_text_change();
                layout_inner();
                Refresh(false);
            }
            wxCommandEvent forwarded(wxEVT_TEXT, GetId());
            forwarded.SetEventObject(this);
            forwarded.SetString(m_text->GetValue());
            ProcessWindowEvent(forwarded);
        });

        m_text->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&)
        {
            wxCommandEvent forwarded(wxEVT_TEXT_ENTER, GetId());
            forwarded.SetEventObject(this);
            forwarded.SetString(m_text->GetValue());
            ProcessWindowEvent(forwarded);
        });

        m_text->Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent& e)
        {
            m_focused = true;
            Refresh(false);
            e.Skip();
        });
        m_text->Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& e)
        {
            m_focused = false;
            Refresh(false);
            e.Skip();
        });

        rebuild_icons();

        Bind(wxEVT_PAINT, &RecessedSearchBox::on_paint, this);
        Bind(wxEVT_SIZE, &RecessedSearchBox::on_size, this);
        Bind(wxEVT_MOTION, &RecessedSearchBox::on_motion, this);
        Bind(wxEVT_LEAVE_WINDOW, &RecessedSearchBox::on_leave, this);
        Bind(wxEVT_LEFT_DOWN, &RecessedSearchBox::on_left_down, this);
        Bind(wxEVT_LEFT_UP, &RecessedSearchBox::on_left_up, this);
        Bind(wxEVT_MOUSE_CAPTURE_LOST, &RecessedSearchBox::on_capture_lost, this);
    }

    RecessedSearchBox::~RecessedSearchBox()
    {
#ifdef __WXGTK3__
        if (m_gtk_css_provider)
        {
            g_object_unref(static_cast<GtkCssProvider*>(m_gtk_css_provider));
            m_gtk_css_provider = nullptr;
        }
#endif
    }

    wxSize RecessedSearchBox::DoGetBestClientSize() const
    {
        return FromDIP(wxSize(240, 26));
    }

    void RecessedSearchBox::apply_gtk_css()
    {
#ifdef __WXGTK3__
        GtkWidget* widget = m_text ? m_text->GetHandle() : nullptr;
        if (!widget)
        {
            return;
        }

        if (!m_gtk_css_provider)
        {
            auto* provider = gtk_css_provider_new();
            gtk_style_context_add_provider(gtk_widget_get_style_context(widget),
                                           GTK_STYLE_PROVIDER(provider),
                                           GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
            m_gtk_css_provider = provider;
        }

        auto to_hex = [](const wxColour& c)
        {
            return std::format("#{:02x}{:02x}{:02x}", c.Red(), c.Green(), c.Blue());
        };

        // Scoped to entry / selection + GTK3 named placeholder_text_color so wxGTK's wildcard `*{...}`
        // never breaks selection or placeholder contrast.
        const std::string css = std::format(
            "@define-color placeholder_text_color {2};\n"
            "entry {{\n"
            "  background-color: {0};\n"
            "  background-image: none;\n"
            "  color: {1};\n"
            "  caret-color: {1};\n"
            "  border: none;\n"
            "  box-shadow: none;\n"
            "  outline: none;\n"
            "  padding: 0px;\n"
            "  min-height: 0px;\n"
            "}}\n"
            "entry:focus {{\n"
            "  border: none;\n"
            "  box-shadow: none;\n"
            "  outline: none;\n"
            "}}\n"
            "entry selection {{\n"
            "  background-color: {3};\n"
            "  color: {4};\n"
            "}}\n",
            to_hex(m_palette.search_bg),
            to_hex(m_palette.search_text),
            to_hex(m_palette.search_placeholder),
            to_hex(m_palette.search_selection_bg),
            to_hex(m_palette.search_selection_fg));

        gtk_css_provider_load_from_data(static_cast<GtkCssProvider*>(m_gtk_css_provider), css.c_str(), -1, nullptr);
#endif
    }

    void RecessedSearchBox::rebuild_icons()
    {
        m_search_icon          = make_svg_icon(icon_id::search, m_palette.search_placeholder, 14);
        m_search_disabled_icon = make_svg_icon(icon_id::search, m_palette.btn_disabled_text, 14);
        m_dropdown_icon        = make_svg_icon(icon_id::dropdown, m_palette.search_placeholder, 10);
        m_dropdown_hover_icon  = make_svg_icon(icon_id::dropdown, m_palette.search_text, 10);
        m_clear_icon           = make_svg_icon(icon_id::clear, m_palette.search_placeholder, 14);
        m_clear_hover_icon     = make_svg_icon(icon_id::clear, m_palette.search_text, 14);
        m_help_icon            = make_svg_icon(icon_id::help, m_palette.search_placeholder, 14);
        m_help_hover_icon      = make_svg_icon(icon_id::help, m_palette.inspector_link, 14);
    }

    void RecessedSearchBox::sync_hover_after_text_change()
    {
        if (!m_has_text && m_hover == button_zone::clear)
        {
            m_hover = button_zone::none;
            SetCursor(wxNullCursor);
            SetToolTip(wxEmptyString);
        }
        if (!m_has_text && m_pressed == button_zone::clear)
        {
            m_pressed = button_zone::none;
        }
    }

    void RecessedSearchBox::apply_theme(const theme_palette& palette)
    {
        m_palette = palette;
        rebuild_icons();
#ifdef __WXGTK3__
        apply_gtk_css();
#else
        if (m_text)
        {
            m_text->SetBackgroundColour(palette.search_bg);
            m_text->SetForegroundColour(palette.search_text);
            m_text->Refresh(false);
        }
#endif
        Refresh(false);
    }

    wxString RecessedSearchBox::GetValue() const
    {
        return m_text ? m_text->GetValue() : wxString{};
    }

    void RecessedSearchBox::ChangeValue(const wxString& value)
    {
        if (m_text)
        {
            m_text->ChangeValue(value);
        }
        const bool now_has = !value.empty();
        if (now_has != m_has_text)
        {
            m_has_text = now_has;
            sync_hover_after_text_change();
            layout_inner();
            Refresh(false);
        }
    }

    bool RecessedSearchBox::IsEmpty() const
    {
        return !m_text || m_text->IsEmpty();
    }

    void RecessedSearchBox::SelectAll()
    {
        if (m_text)
        {
            m_text->SelectAll();
        }
    }

    void RecessedSearchBox::SetFocus()
    {
        if (m_text)
        {
            m_text->SetFocus();
        }
    }

    bool RecessedSearchBox::Enable(const bool enable)
    {
        const bool changed = wxPanel::Enable(enable);
        if (m_text)
        {
            m_text->Enable(enable);
        }
        if (!enable)
        {
            m_hover   = button_zone::none;
            m_pressed = button_zone::none;
            if (HasCapture())
            {
                ReleaseMouse();
            }
            SetCursor(wxNullCursor);
            SetToolTip(wxEmptyString);
        }
        Refresh(false);
        return changed;
    }

    wxRect RecessedSearchBox::history_rect() const
    {
        if (!IsEnabled())
        {
            return {};
        }
        const wxSize sz = GetClientSize();
        return wxRect(FromDIP(4), 1, FromDIP(28), sz.y - 2);
    }

    wxRect RecessedSearchBox::history_anchor_screen_rect() const
    {
        const wxRect r = history_rect();
        return wxRect(ClientToScreen(r.GetPosition()), r.GetSize());
    }

    wxRect RecessedSearchBox::help_rect() const
    {
        const wxSize sz = GetClientSize();
        const int    s  = FromDIP(18);
        return wxRect(sz.x - s - FromDIP(5), (sz.y - s) / 2, s, s);
    }

    wxRect RecessedSearchBox::clear_rect() const
    {
        if (!m_has_text || !IsEnabled())
        {
            return {};
        }
        const wxRect hr = help_rect();
        const int    s  = FromDIP(18);
        return wxRect(hr.x - s - FromDIP(2), (GetClientSize().y - s) / 2, s, s);
    }

    RecessedSearchBox::button_zone RecessedSearchBox::hit_test(const wxPoint& pt) const
    {
        if (history_rect().Contains(pt))
        {
            return button_zone::history;
        }
        if (clear_rect().Contains(pt))
        {
            return button_zone::clear;
        }
        if (help_rect().Contains(pt))
        {
            return button_zone::help;
        }
        return button_zone::none;
    }

    void RecessedSearchBox::layout_inner()
    {
        if (!m_text)
        {
            return;
        }
        const wxSize sz      = GetClientSize();
        const int    left    = FromDIP(34);
        const int    right   = m_has_text ? FromDIP(46) : FromDIP(26);
        const int    avail_w = std::max(10, sz.x - left - right);
        const int    text_h  = std::min(sz.y - FromDIP(4), std::max(FromDIP(16), m_text->GetBestSize().y));
        const int    y       = std::max(1, (sz.y - text_h) / 2);
        m_text->SetSize(left, y, avail_w, text_h);
    }

    void RecessedSearchBox::on_size(wxSizeEvent& event)
    {
        layout_inner();
        Refresh(false);
        event.Skip();
    }

    void RecessedSearchBox::on_paint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC dc{this};
        const wxSize          sz = GetClientSize();
        if (sz.x <= 4 || sz.y <= 4)
        {
            return;
        }

        std::unique_ptr<wxGraphicsContext> gc{wxGraphicsContext::Create(dc)};
        if (!gc)
        {
            return;
        }

        paint_control_backdrop(*gc, this, sz, m_palette);

        const double radius = sz.y / 2.0;

        // Recessed capsule fill.
        gc->SetBrush(wxBrush(m_palette.search_bg));
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->DrawRoundedRectangle(0.5, 0.5, sz.x - 1.0, sz.y - 1.0, radius);

        // Subtle inset shadow along the top inner edge.
        gc->SetPen(wxPen(m_palette.search_inner_shadow, 1.5));
        gc->StrokeLine(radius * 0.8, 1.5, sz.x - radius * 0.8, 1.5);

        // Outer border or Aqua focus ring.
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
        gc->SetPen(wxPen(m_focused ? m_palette.focus_ring : m_palette.search_border, m_focused ? 1.5 : 1.0));
        gc->DrawRoundedRectangle(0.5, 0.5, sz.x - 1.0, sz.y - 1.0, radius);

        // Magnifying glass + recent/saved dropdown chevron on the left.
        const int      ic_sz = FromDIP(14);
        const wxBitmap s_bmp = (IsEnabled() ? m_search_icon : m_search_disabled_icon).GetBitmapFor(this);
        gc->DrawBitmap(s_bmp, FromDIP(8), (sz.y - ic_sz) / 2.0, ic_sz, ic_sz);
        if (IsEnabled())
        {
            const int      dd_sz = FromDIP(9);
            const wxBitmap d_bmp =
                (m_hover == button_zone::history ? m_dropdown_hover_icon : m_dropdown_icon).GetBitmapFor(this);
            gc->DrawBitmap(d_bmp, FromDIP(22), (sz.y - dd_sz) / 2.0 + FromDIP(1), dd_sz, dd_sz);
        }

        // Clear '×' glyph when non-empty.
        if (const wxRect cr = clear_rect(); !cr.IsEmpty())
        {
            const wxBitmap c_bmp = (m_hover == button_zone::clear ? m_clear_hover_icon : m_clear_icon).GetBitmapFor(this);
            gc->DrawBitmap(c_bmp, cr.x + (cr.width - ic_sz) / 2.0, cr.y + (cr.height - ic_sz) / 2.0, ic_sz, ic_sz);
        }

        // Help '?' glyph on the right.
        const wxRect   hr    = help_rect();
        const wxBitmap h_bmp = (m_hover == button_zone::help ? m_help_hover_icon : m_help_icon).GetBitmapFor(this);
        gc->DrawBitmap(h_bmp, hr.x + (hr.width - ic_sz) / 2.0, hr.y + (hr.height - ic_sz) / 2.0, ic_sz, ic_sz);
    }

    void RecessedSearchBox::on_motion(wxMouseEvent& event)
    {
        const button_zone z = hit_test(event.GetPosition());
        if (z != m_hover)
        {
            m_hover = z;
            SetCursor(z != button_zone::none ? wxCursor(wxCURSOR_HAND) : wxNullCursor);
            if (z == button_zone::history)
            {
                SetToolTip(_("Recent and saved searches"));
            }
            else if (z == button_zone::clear)
            {
                SetToolTip(_("Clear search"));
            }
            else if (z == button_zone::help)
            {
                SetToolTip(_("Search syntax and shortcuts (F1)"));
            }
            else
            {
                SetToolTip(wxEmptyString);
            }
            Refresh(false);
        }
    }

    void RecessedSearchBox::on_leave(wxMouseEvent&)
    {
        if (m_hover != button_zone::none)
        {
            m_hover = button_zone::none;
            SetCursor(wxNullCursor);
            SetToolTip(wxEmptyString);
            Refresh(false);
        }
    }

    void RecessedSearchBox::on_left_down(wxMouseEvent& event)
    {
        m_pressed = hit_test(event.GetPosition());
        if (m_pressed != button_zone::none)
        {
            if (!HasCapture())
            {
                CaptureMouse();
            }
            return;
        }
        if (m_text && IsEnabled())
        {
            m_text->SetFocus();
        }
    }

    void RecessedSearchBox::on_left_up(wxMouseEvent& event)
    {
        const button_zone was = m_pressed;
        m_pressed             = button_zone::none;
        if (HasCapture())
        {
            ReleaseMouse();
        }
        const button_zone z = hit_test(event.GetPosition());
        if (was == button_zone::history && z == button_zone::history && IsEnabled())
        {
            wxCommandEvent ev(EVT_SEARCH_HISTORY_MENU, GetId());
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
            return;
        }
        if (was == button_zone::clear && z == button_zone::clear && IsEnabled())
        {
            ChangeValue(wxEmptyString);
            wxCommandEvent ev(wxEVT_SEARCHCTRL_CANCEL_BTN, GetId());
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
            SetFocus();
            return;
        }
        if (was == button_zone::help && z == button_zone::help)
        {
            wxCommandEvent ev(EVT_SEARCH_HELP, GetId());
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
            return;
        }
    }

    void RecessedSearchBox::on_capture_lost(wxMouseCaptureLostEvent&)
    {
        m_pressed = button_zone::none;
        m_hover   = button_zone::none;
        SetCursor(wxNullCursor);
        SetToolTip(wxEmptyString);
        Refresh(false);
    }

    // ==================== UnifiedToolbar ====================

    UnifiedToolbar::UnifiedToolbar(wxWindow*        parent,
                                   const wxWindowID sidebar_id,
                                   const wxWindowID open_id,
                                   const wxWindowID save_id,
                                   const wxWindowID open_folder_id,
                                   const wxWindowID settings_id,
                                   const wxWindowID filter_id,
                                   const wxWindowID back_id,
                                   const wxWindowID forward_id,
                                   const wxWindowID search_id) :
        wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxTAB_TRAVERSAL)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);

        auto* sizer = new wxBoxSizer(wxHORIZONTAL);

        m_sidebarBtn = new TactileButton(this, sidebar_id, wxEmptyString, icon_id::sidebar, false, false, true);
        m_sidebarBtn->SetToolTip(_("Toggle navigation panel (Ctrl+B)"));

        m_openBtn = new TactileButton(this, open_id, _("Open"), icon_id::open_library, false, false, true);
        m_openBtn->SetToolTip(_("Open an INPX library (Ctrl+O)"));

        m_saveBtn = new TactileButton(this, save_id, _("Save"), icon_id::save_book, false, false, true);
        m_saveBtn->SetToolTip(_("Save selected book (Ctrl+S)"));

        m_folderBtn = new TactileButton(this, open_folder_id, wxEmptyString, icon_id::open_folder, false, false, true);
        m_folderBtn->SetToolTip(_("Open output folder (Ctrl+Shift+O)"));

        m_settingsBtn = new TactileButton(this, settings_id, wxEmptyString, icon_id::settings, false, false, true);
        m_settingsBtn->SetToolTip(_("Settings (Ctrl+,)"));

        m_filter = new SegmentedFilter(this, filter_id);
        m_filter->SetToolTip(_("Filter active or deleted books"));

        m_backBtn = new TactileButton(this, back_id, wxEmptyString, icon_id::history_back, false, false, true);
        m_backBtn->SetToolTip(_("Previous search (Alt+Left)"));
        m_backBtn->Enable(false);

        m_forwardBtn = new TactileButton(this, forward_id, wxEmptyString, icon_id::history_forward, false, false, true);
        m_forwardBtn->SetToolTip(_("Next search (Alt+Right)"));
        m_forwardBtn->Enable(false);

        m_search = new RecessedSearchBox(this, search_id);

        const int gap = FromDIP(5);
        const int pad = FromDIP(8);

        sizer->AddSpacer(pad);
        sizer->Add(m_sidebarBtn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(6));
        sizer->AddSpacer(gap);
        sizer->Add(m_openBtn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(6));
        sizer->AddSpacer(gap);
        sizer->Add(m_saveBtn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(6));
        sizer->AddSpacer(gap);
        sizer->Add(m_folderBtn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(6));
        sizer->AddSpacer(gap);
        sizer->Add(m_settingsBtn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(6));
        sizer->AddSpacer(FromDIP(10));
        sizer->Add(m_filter, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(6));
        sizer->AddSpacer(FromDIP(10));
        sizer->Add(m_backBtn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(6));
        sizer->AddSpacer(FromDIP(3));
        sizer->Add(m_forwardBtn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(6));
        sizer->AddSpacer(FromDIP(6));
        sizer->Add(m_search, 1, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(6));
        sizer->AddSpacer(pad);

        SetSizer(sizer);

        Bind(wxEVT_PAINT, &UnifiedToolbar::on_paint, this);
        Bind(wxEVT_SIZE, &UnifiedToolbar::on_size, this);
    }

    void UnifiedToolbar::apply_theme(const theme_palette& palette)
    {
        m_palette = palette;
        SetBackgroundColour(palette.toolbar_mid);
        m_sidebarBtn->apply_theme(palette);
        m_openBtn->apply_theme(palette);
        m_saveBtn->apply_theme(palette);
        m_folderBtn->apply_theme(palette);
        m_settingsBtn->apply_theme(palette);
        m_filter->apply_theme(palette);
        m_backBtn->apply_theme(palette);
        m_forwardBtn->apply_theme(palette);
        m_search->apply_theme(palette);
        Refresh(false);
    }

    void UnifiedToolbar::set_open_enabled(const bool enabled)
    {
        m_openBtn->Enable(enabled);
    }

    void UnifiedToolbar::set_save_enabled(const bool enabled)
    {
        m_saveBtn->Enable(enabled);
    }

    void UnifiedToolbar::set_history_enabled(const bool can_back, const bool can_forward)
    {
        m_backBtn->Enable(can_back);
        m_forwardBtn->Enable(can_forward);
    }

    void UnifiedToolbar::update_compact_mode()
    {
        const int  w       = GetClientSize().x;
        const bool compact = w > 0 && w < FromDIP(880);
        if (compact != m_compact)
        {
            m_compact = compact;
            m_openBtn->set_compact(compact);
            m_saveBtn->set_compact(compact);
            Layout();
        }
    }

    void UnifiedToolbar::on_size(wxSizeEvent& event)
    {
        update_compact_mode();
        Refresh(false);
        event.Skip();
    }

    void UnifiedToolbar::on_paint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC              dc{this};
        const wxSize                       sz = GetClientSize();
        std::unique_ptr<wxGraphicsContext> gc{wxGraphicsContext::Create(dc)};
        if (!gc || sz.x <= 0 || sz.y <= 0)
        {
            return;
        }

        draw_vertical_3stop_gradient(*gc, wxRect(wxPoint(0, 0), sz), m_palette.toolbar_top, m_palette.toolbar_mid, m_palette.toolbar_bottom);

        gc->SetPen(wxPen(m_palette.toolbar_highlight, 1));
        gc->StrokeLine(0, 0.5, sz.x, 0.5);

        gc->SetPen(wxPen(m_palette.toolbar_border, 1));
        gc->StrokeLine(0, sz.y - 0.5, sz.x, sz.y - 0.5);
    }

    // ==================== TactileBanner ====================

    TactileBanner::TactileBanner(wxWindow* parent) :
        wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);

        auto* sizer = new wxBoxSizer(wxHORIZONTAL);
        sizer->AddStretchSpacer(1);

        m_openFolderBtn = new TactileButton(this, wxID_ANY, _("Open folder"), icon_id::open_folder, false, false, true);
        m_cancelBtn     = new TactileButton(this, wxID_ANY, _("Cancel"), std::nullopt, false, false, true);
        m_cancelBtn->Hide();
        m_closeBtn      = new TactileButton(this, wxID_ANY, wxEmptyString, icon_id::clear, false, false, true);
        m_closeBtn->SetToolTip(_("Dismiss"));

        sizer->Add(m_openFolderBtn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(4));
        sizer->Add(m_cancelBtn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(4));
        sizer->AddSpacer(FromDIP(5));
        sizer->Add(m_closeBtn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM, FromDIP(4));
        sizer->AddSpacer(FromDIP(8));

        SetSizer(sizer);
        SetMinSize(wxSize(-1, FromDIP(34)));

        m_openFolderBtn->Bind(EVT_TACTILE_CLICK, [this](wxCommandEvent&)
        {
            wxCommandEvent ev(EVT_BANNER_OPEN_FOLDER, GetId());
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
        });
        m_cancelBtn->Bind(EVT_TACTILE_CLICK, [this](wxCommandEvent&)
        {
            wxCommandEvent ev(EVT_BANNER_CANCEL, GetId());
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
        });
        m_closeBtn->Bind(EVT_TACTILE_CLICK, [this](wxCommandEvent&) { dismiss(); });

        Bind(wxEVT_PAINT, &TactileBanner::on_paint, this);
        Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(false); e.Skip(); });

        Hide();
    }

    void TactileBanner::apply_theme(const theme_palette& palette)
    {
        m_palette = palette;
        SetBackgroundColour(palette.banner_bg);
        m_openFolderBtn->apply_theme(palette);
        m_cancelBtn->apply_theme(palette);
        m_closeBtn->apply_theme(palette);
        Refresh(false);
    }

    void TactileBanner::show_message(const wxString& message, const std::filesystem::path& folder)
    {
        m_message = message;
        m_folder  = folder;
        m_cancelBtn->Hide();
        m_openFolderBtn->Show(!folder.empty());
        m_closeBtn->Show();
        Show();
        Layout();
        Refresh(false);
        if (auto* parent = GetParent())
        {
            parent->Layout();
        }
    }

    void TactileBanner::show_progress(const wxString& message)
    {
        m_message = message;
        m_folder.clear();
        m_openFolderBtn->Hide();
        m_closeBtn->Hide();
        m_cancelBtn->Show();
        const bool was_shown = IsShown();
        Show();
        Layout();
        Refresh(false);
        if (!was_shown)
        {
            if (auto* parent = GetParent())
            {
                parent->Layout();
            }
        }
    }

    void TactileBanner::dismiss()
    {
        if (!IsShown())
        {
            return;
        }
        Hide();
        if (auto* parent = GetParent())
        {
            parent->Layout();
        }
    }

    void TactileBanner::on_paint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC dc{this};
        const wxSize          sz = GetClientSize();
        dc.SetBrush(wxBrush(m_palette.banner_bg));
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.DrawRectangle(wxRect(wxPoint(0, 0), sz));

        dc.SetPen(wxPen(m_palette.banner_border, 1));
        dc.DrawLine(0, sz.y - 1, sz.x, sz.y - 1);

        int right_edge = sz.x;
        if (m_openFolderBtn->IsShown())
        {
            right_edge = m_openFolderBtn->GetPosition().x;
        }
        else if (m_cancelBtn->IsShown())
        {
            right_edge = m_cancelBtn->GetPosition().x;
        }
        else if (m_closeBtn->IsShown())
        {
            right_edge = m_closeBtn->GetPosition().x;
        }
        const int pad_x      = FromDIP(12);
        const int avail_w    = std::max(0, right_edge - pad_x * 2);

        dc.SetFont(GetFont());
        dc.SetTextForeground(m_palette.banner_text);
        const wxString clipped = ellipsize_text(dc, m_message, avail_w);
        const wxSize   tsz     = dc.GetTextExtent(clipped);
        dc.DrawText(clipped, pad_x, (sz.y - tsz.y) / 2);
    }

    // ==================== TactileSplitter ====================

    TactileSplitter::TactileSplitter(wxWindow* parent, const wxWindowID id) :
        wxSplitterWindow(parent, id, wxDefaultPosition, wxDefaultSize, wxSP_NOBORDER | wxSP_LIVE_UPDATE)
    {
    }

    void TactileSplitter::apply_theme(const theme_palette& palette)
    {
        m_palette = palette;
        SetBackgroundColour(palette.inspector_bg);
        Refresh(false);
    }

    void TactileSplitter::DrawSash(wxDC& dc)
    {
        if (!IsSplit())
        {
            return;
        }
        const int    sash_pos = GetSashPosition();
        const int    sash_sz  = GetSashSize();
        const wxSize sz       = GetClientSize();

        if (GetSplitMode() == wxSPLIT_VERTICAL)
        {
            dc.SetBrush(wxBrush(m_palette.inspector_bg));
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.DrawRectangle(sash_pos, 0, sash_sz, sz.y);

            dc.SetPen(wxPen(m_palette.split_line, 1));
            dc.DrawLine(sash_pos, 0, sash_pos, sz.y);
        }
        else
        {
            dc.SetBrush(wxBrush(m_palette.inspector_bg));
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.DrawRectangle(0, sash_pos, sz.x, sash_sz);

            dc.SetPen(wxPen(m_palette.split_line, 1));
            dc.DrawLine(0, sash_pos, sz.x, sash_pos);
        }
    }

    // ==================== TactileStatusBar ====================

    TactileStatusBar::TactileStatusBar(wxWindow* parent, const wxWindowID id) :
        wxPanel(parent, id, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);

        Bind(wxEVT_PAINT, &TactileStatusBar::on_paint, this);
        Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(false); e.Skip(); });
        Bind(wxEVT_MOTION, &TactileStatusBar::on_motion, this);
        Bind(wxEVT_LEAVE_WINDOW, &TactileStatusBar::on_leave, this);
        Bind(wxEVT_LEFT_DOWN, &TactileStatusBar::on_left_down, this);
        Bind(wxEVT_LEFT_UP, &TactileStatusBar::on_left_up, this);
        Bind(wxEVT_MOUSE_CAPTURE_LOST, &TactileStatusBar::on_capture_lost, this);
    }

    wxSize TactileStatusBar::DoGetBestClientSize() const
    {
        return wxSize(-1, FromDIP(26));
    }

    void TactileStatusBar::apply_theme(const theme_palette& palette)
    {
        m_palette = palette;
        SetBackgroundColour(palette.status_bottom);
        Refresh(false);
    }

    void TactileStatusBar::set_left_text(const wxString& text)
    {
        if (m_left_text == text)
        {
            return;
        }
        m_left_text = text;
        Refresh(false);
    }

    void TactileStatusBar::set_right_text(const wxString& text)
    {
        if (m_right_text == text)
        {
            return;
        }
        m_right_text = text;
        Refresh(false);
    }

    void TactileStatusBar::set_format_label(const wxString& short_label)
    {
        const wxString next = wxString::Format(_("Format: %s"), short_label) + wxString::FromUTF8(" \xE2\x96\xBE");
        if (m_format_text == next)
        {
            return;
        }
        m_format_text = next;
        Refresh(false);
    }

    void TactileStatusBar::set_opds_label(const wxString& label)
    {
        if (m_opds_text == label)
        {
            return;
        }
        m_opds_text = label;
        if (m_opds_text.empty())
        {
            m_opds_rect    = {};
            m_opds_hover   = false;
            m_opds_pressed = false;
        }
        Refresh(false);
    }

    wxRect TactileStatusBar::format_badge_screen_rect() const
    {
        return wxRect(ClientToScreen(m_badge_rect.GetPosition()), m_badge_rect.GetSize());
    }

    int TactileStatusBar::max_right_text_width(const wxSize& sz) const
    {
        return std::max(0, sz.x / 3);
    }

    wxRect TactileStatusBar::compute_format_badge_rect(const wxSize& sz, wxReadOnlyDC& dc) const
    {
        if (m_format_text.empty())
        {
            return {};
        }

        const int pad_right = FromDIP(10);
        const int gap       = FromDIP(10);
        const int max_rw    = max_right_text_width(sz);
        const int right_w   = m_right_text.empty() ? 0 : std::min(max_rw, dc.GetTextExtent(m_right_text).x);
        const int right_x   = sz.x - pad_right - right_w;

        const wxSize bsz = dc.GetTextExtent(m_format_text);
        const int    bw  = bsz.x + FromDIP(12);
        const int    bh  = FromDIP(18);
        const int    bx  = right_x - (right_w > 0 ? gap : 0) - bw;
        if (bx < FromDIP(120))
        {
            return {};
        }
        return wxRect(bx, (sz.y - bh) / 2, bw, bh);
    }

    wxRect TactileStatusBar::compute_opds_badge_rect(const wxSize& sz, wxReadOnlyDC& dc, const wxRect& fmt_rect) const
    {
        if (m_opds_text.empty())
        {
            return {};
        }

        const int pad_right = FromDIP(10);
        const int gap       = FromDIP(8);
        int       anchor_x  = sz.x - pad_right;
        if (!fmt_rect.IsEmpty())
        {
            anchor_x = fmt_rect.x - gap;
        }
        else if (!m_right_text.empty())
        {
            const int max_rw  = max_right_text_width(sz);
            const int right_w = std::min(max_rw, dc.GetTextExtent(m_right_text).x);
            anchor_x          = sz.x - pad_right - right_w - gap;
        }

        const wxSize osz = dc.GetTextExtent(m_opds_text);
        const int    ow  = osz.x + FromDIP(12);
        const int    oh  = FromDIP(18);
        const int    ox  = anchor_x - ow;
        if (ox < FromDIP(120))
        {
            return {};
        }
        return wxRect(ox, (sz.y - oh) / 2, ow, oh);
    }

    void TactileStatusBar::on_paint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC dc{this};
        const wxSize          sz = GetClientSize();
        if (sz.x <= 0 || sz.y <= 0)
        {
            return;
        }

        // Measure all status runs with dc BEFORE creating wxGraphicsContext (avoids MSW GDI/GDI+ interleaving).
        wxFont font = GetFont();
        font.MakeSmaller();
        dc.SetFont(font);

        const int pad_x = FromDIP(10);
        m_badge_rect    = compute_format_badge_rect(sz, dc);
        m_opds_rect     = compute_opds_badge_rect(sz, dc, m_badge_rect);

        int      right_limit = sz.x - pad_x;
        wxString rtxt;
        wxSize   rsz;
        if (!m_right_text.empty())
        {
            const int max_rw = max_right_text_width(sz);
            rtxt             = ellipsize_text(dc, m_right_text, max_rw);
            rsz              = dc.GetTextExtent(rtxt);
            right_limit      = sz.x - pad_x - rsz.x - FromDIP(10);
        }

        wxSize bsz;
        if (!m_badge_rect.IsEmpty())
        {
            bsz         = dc.GetTextExtent(m_format_text);
            right_limit = m_badge_rect.x - FromDIP(10);
        }

        wxSize osz;
        if (!m_opds_rect.IsEmpty())
        {
            osz         = dc.GetTextExtent(m_opds_text);
            right_limit = m_opds_rect.x - FromDIP(10);
        }

        const int left_avail = std::max(0, right_limit - pad_x);
        wxString  ltxt;
        wxSize    lsz;
        if (left_avail > 0 && !m_left_text.empty())
        {
            ltxt = ellipsize_text(dc, m_left_text, left_avail);
            lsz  = dc.GetTextExtent(ltxt);
        }

        std::unique_ptr<wxGraphicsContext> gc{wxGraphicsContext::Create(dc)};
        if (!gc)
        {
            return;
        }

        draw_vertical_3stop_gradient(*gc,
                                     wxRect(wxPoint(0, 0), sz),
                                     m_palette.status_top,
                                     blend_mid(m_palette.status_top, m_palette.status_bottom),
                                     m_palette.status_bottom);

        gc->SetPen(wxPen(m_palette.toolbar_border, 1));
        gc->StrokeLine(0, 0.5, sz.x, 0.5);
        gc->SetPen(wxPen(m_palette.toolbar_highlight, 1));
        gc->StrokeLine(0, 1.5, sz.x, 1.5);

        if (!rtxt.empty())
        {
            gc->SetFont(font, m_palette.status_text);
            gc->DrawText(rtxt, sz.x - pad_x - rsz.x, (sz.y - rsz.y) / 2.0);
        }

        if (!m_badge_rect.IsEmpty())
        {
            const wxColour top = m_badge_hover ? m_palette.btn_hover_top : m_palette.chip_top;
            const wxColour bot = m_badge_hover ? m_palette.btn_hover_bottom : m_palette.chip_bottom;
            draw_vertical_3stop_gradient(*gc, m_badge_rect, top, blend_mid(top, bot), bot, FromDIP(4));
            gc->SetBrush(*wxTRANSPARENT_BRUSH);
            gc->SetPen(wxPen(m_palette.chip_border, 1));
            gc->DrawRoundedRectangle(m_badge_rect.x + 0.5,
                                     m_badge_rect.y + 0.5,
                                     m_badge_rect.width - 1.0,
                                     m_badge_rect.height - 1.0,
                                     FromDIP(4));

            gc->SetFont(font, m_palette.btn_text);
            gc->DrawText(m_format_text,
                         m_badge_rect.x + (m_badge_rect.width - bsz.x) / 2.0,
                         m_badge_rect.y + (m_badge_rect.height - bsz.y) / 2.0);
        }

        if (!m_opds_rect.IsEmpty())
        {
            const wxColour top = m_opds_hover ? m_palette.accent_hover_top : m_palette.accent_top;
            const wxColour bot = m_opds_hover ? m_palette.accent_hover_bottom : m_palette.accent_bottom;
            draw_vertical_3stop_gradient(*gc, m_opds_rect, top, blend_mid(top, bot), bot, FromDIP(4));
            gc->SetBrush(*wxTRANSPARENT_BRUSH);
            gc->SetPen(wxPen(m_palette.accent_border, 1));
            gc->DrawRoundedRectangle(m_opds_rect.x + 0.5,
                                     m_opds_rect.y + 0.5,
                                     m_opds_rect.width - 1.0,
                                     m_opds_rect.height - 1.0,
                                     FromDIP(4));

            gc->SetFont(font, m_palette.accent_text);
            gc->DrawText(m_opds_text,
                         m_opds_rect.x + (m_opds_rect.width - osz.x) / 2.0,
                         m_opds_rect.y + (m_opds_rect.height - osz.y) / 2.0);
        }

        if (!ltxt.empty())
        {
            gc->SetFont(font, m_palette.status_text);
            gc->DrawText(ltxt, pad_x, (sz.y - lsz.y) / 2.0);
        }
    }

    void TactileStatusBar::on_motion(wxMouseEvent& event)
    {
        const bool over_fmt  = !m_badge_rect.IsEmpty() && m_badge_rect.Contains(event.GetPosition());
        const bool over_opds = !m_opds_rect.IsEmpty() && m_opds_rect.Contains(event.GetPosition());
        if (over_fmt != m_badge_hover || over_opds != m_opds_hover)
        {
            m_badge_hover = over_fmt;
            m_opds_hover  = over_opds;
            SetCursor((over_fmt || over_opds) ? wxCursor(wxCURSOR_HAND) : wxNullCursor);
            if (over_opds)
            {
                SetToolTip(_("Click to open OPDS Server settings"));
            }
            else if (over_fmt)
            {
                SetToolTip(_("Click to change default export format"));
            }
            else
            {
                SetToolTip(wxString{});
            }
            Refresh(false);
        }
    }

    void TactileStatusBar::on_leave(wxMouseEvent&)
    {
        if (m_badge_hover || m_opds_hover)
        {
            m_badge_hover = false;
            m_opds_hover  = false;
            SetCursor(wxNullCursor);
            SetToolTip(wxEmptyString);
            Refresh(false);
        }
    }

    void TactileStatusBar::on_left_down(wxMouseEvent& event)
    {
        if (!m_opds_rect.IsEmpty() && m_opds_rect.Contains(event.GetPosition()))
        {
            m_opds_pressed = true;
            if (!HasCapture()) CaptureMouse();
            return;
        }
        if (!m_badge_rect.IsEmpty() && m_badge_rect.Contains(event.GetPosition()))
        {
            m_badge_pressed = true;
            if (!HasCapture()) CaptureMouse();
        }
    }

    void TactileStatusBar::on_left_up(wxMouseEvent& event)
    {
        const bool was_fmt  = m_badge_pressed;
        const bool was_opds = m_opds_pressed;
        m_badge_pressed     = false;
        m_opds_pressed      = false;
        if (HasCapture()) ReleaseMouse();

        if (was_opds && !m_opds_rect.IsEmpty() && m_opds_rect.Contains(event.GetPosition()))
        {
            wxCommandEvent ev(EVT_STATUS_OPDS_CLICK, GetId());
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
            return;
        }
        if (was_fmt && !m_badge_rect.IsEmpty() && m_badge_rect.Contains(event.GetPosition()))
        {
            wxCommandEvent ev(EVT_STATUS_FORMAT_CLICK, GetId());
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
        }
    }

    void TactileStatusBar::on_capture_lost(wxMouseCaptureLostEvent&)
    {
        m_badge_pressed = false;
        m_badge_hover   = false;
        m_opds_pressed  = false;
        m_opds_hover    = false;
        SetCursor(wxNullCursor);
        Refresh(false);
    }

    // ==================== BookHeroPanel ====================

    class BookHeroPanel::MetaView : public wxPanel
    {
    public:
        explicit MetaView(wxWindow* parent) :
            wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
        {
            SetBackgroundStyle(wxBG_STYLE_PAINT);

            Bind(wxEVT_PAINT, &MetaView::on_paint, this);
            Bind(wxEVT_SIZE, [this](wxSizeEvent& e)
            {
                const int w = GetClientSize().x;
                if (m_has_book && w > 20)
                {
                    const int needed = compute_geometry(w);
                    if (needed != m_content_height)
                    {
                        schedule_height_update(needed);
                    }
                }
                Refresh(false);
                e.Skip();
            });
            Bind(wxEVT_MOTION, &MetaView::on_motion, this);
            Bind(wxEVT_LEAVE_WINDOW, &MetaView::on_leave, this);
            Bind(wxEVT_LEFT_DOWN, &MetaView::on_left_down, this);
            Bind(wxEVT_LEFT_UP, &MetaView::on_left_up, this);
            Bind(wxEVT_MOUSE_CAPTURE_LOST, &MetaView::on_capture_lost, this);
        }

        void apply_theme(const theme_palette& palette)
        {
            m_palette = palette;
            SetBackgroundColour(palette.inspector_bg);
            Refresh(false);
        }

        display_state set_book(const litrealm::book_item& book)
        {
            display_state st{};
            m_title = from_utf8(book.title);

            m_authors.clear();
            constexpr size_t max_hero_authors = 2;
            const size_t     show_authors     = std::min(book.authors.size(), max_hero_authors);
            for (size_t i = 0; i < show_authors; ++i)
            {
                m_authors.push_back(book.authors[i].full_name());
            }
            m_extra_authors      = book.authors.size() > max_hero_authors ? book.authors.size() - max_hero_authors : 0;
            st.authors_truncated = m_extra_authors > 0;

            m_series_name = book.series.name;
            m_series_num  = book.series.num_in_series;

            wxString meta;
            auto append_meta = [&](const wxString& part)
            {
                if (part.empty()) return;
                if (!meta.empty()) meta += wxString::FromUTF8(" \xC2\xB7 ");
                meta += part;
            };
            append_meta(format_year(book));
            if (!book.lang.empty())
            {
                append_meta(from_utf8(book.lang).Upper());
            }
            append_meta(format_size(book.file.size));
            m_meta_line  = meta;
            m_rate       = book.rate;
            m_is_deleted = book.is_deleted;

            m_genres.clear();
            constexpr size_t max_hero_genres = 4;
            const size_t     show_genres     = std::min(book.genres.size(), max_hero_genres);
            for (size_t i = 0; i < show_genres; ++i)
            {
                m_genres.push_back(book.genres[i]);
            }
            m_extra_genres      = book.genres.size() > max_hero_genres ? book.genres.size() - max_hero_genres : 0;
            st.genres_truncated = m_extra_genres > 0;

            m_hover_idx   = -1;
            m_pressed_idx = -1;
            m_has_book    = true;
            const int w      = GetClientSize().x > 20 ? GetClientSize().x : FromDIP(160);
            const int needed = compute_geometry(w);
            apply_content_height(needed);
            Refresh(false);
            return st;
        }

        void clear()
        {
            m_has_book    = false;
            m_hover_idx   = -1;
            m_pressed_idx = -1;
            if (HasCapture())
            {
                ReleaseMouse();
            }
            m_links.clear();
            SetCursor(wxNullCursor);
            Refresh(false);
        }

        void relayout_for_width(const int width)
        {
            if (!m_has_book)
            {
                return;
            }
            const int w      = width > 20 ? width : FromDIP(140);
            const int needed = compute_geometry(w);
            apply_content_height(needed);
            Refresh(false);
        }

    private:
        struct link_hit
        {
            wxRect      rect;
            wxPoint     text_pos;
            wxString    label;
            wxString    tooltip;
            std::string action; // "author:..." / "series:..." / "genre:..."
            bool        is_chip{};
        };

        wxFont title_font() const
        {
            wxFont base = GetFont();
            wxFont f(base.GetPointSize() + 2, wxFONTFAMILY_ROMAN, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD);
            return f;
        }

        wxFont small_font() const
        {
            wxFont f = GetFont();
            f.MakeSmaller();
            return f;
        }

        void apply_content_height(const int needed)
        {
            if (needed == m_content_height || needed <= 0)
            {
                return;
            }
            m_content_height = needed;
            SetMinSize(wxSize(FromDIP(120), m_content_height));
            if (auto* p = GetParent())
            {
                p->InvalidateBestSize();
                p->Layout();
                if (auto* gp = p->GetParent())
                {
                    gp->Layout();
                }
            }
        }

        void schedule_height_update(const int needed)
        {
            m_pending_height = needed;
            if (m_height_layout_pending)
            {
                return;
            }
            m_height_layout_pending = true;
            CallAfter([this]
            {
                m_height_layout_pending = false;
                apply_content_height(m_pending_height);
                Refresh(false);
            });
        }

        // Pure geometry calculation (no SetMinSize or Layout calls; safe from on_size/on_paint).
        int compute_geometry(const int avail_w)
        {
            m_links.clear();
            m_title_lines.clear();
            m_layout_width = avail_w;

            if (!m_has_book || avail_w <= 20)
            {
                return m_content_height;
            }

            wxInfoDC dc{this};
            int      y = FromDIP(2);

            // 1. Bold serif title (max 3 lines).
            dc.SetFont(title_font());
            m_title_lines = wrap_lines(dc, m_title, avail_w, 3);
            m_title_lh    = dc.GetCharHeight() + FromDIP(2);
            y += static_cast<int>(m_title_lines.size()) * m_title_lh + FromDIP(4);

            // 2. Authors row (wrapped cleanly across links, always keeping "+N" inside avail_w).
            dc.SetFont(GetFont());
            const int body_lh    = dc.GetCharHeight() + FromDIP(2);
            m_authors_y          = y;
            m_extra_authors_text = m_extra_authors > 0 ? wxString::Format("+%zu", m_extra_authors) : wxString{};
            if (m_authors.empty())
            {
                y += body_lh + FromDIP(2);
            }
            else
            {
                int       x       = 0;
                const int comma_w = dc.GetTextExtent(", ").x;
                const int extra_w =
                    m_extra_authors > 0 ? (FromDIP(4) + dc.GetTextExtent(m_extra_authors_text).x) : 0;

                for (size_t i = 0; i < m_authors.size(); ++i)
                {
                    const bool is_last   = (i + 1 == m_authors.size());
                    const int  tail_res  = is_last ? extra_w : 0;
                    const wxString full  = from_utf8(m_authors[i]);
                    const int  full_w    = dc.GetTextExtent(full).x;
                    if (i > 0 && x + comma_w + full_w + tail_res > avail_w)
                    {
                        x = 0;
                        y += body_lh;
                    }
                    else if (i > 0)
                    {
                        x += comma_w;
                    }
                    const int      budget = std::max(FromDIP(24), avail_w - x - tail_res);
                    const wxString label  = ellipsize_text(dc, full, budget);
                    const int      w      = dc.GetTextExtent(label).x;
                    m_links.push_back(link_hit{
                        .rect     = wxRect(x, y, w, body_lh),
                        .text_pos = wxPoint(x, y),
                        .label    = label,
                        .action   = "author:" + m_authors[i],
                        .is_chip  = false,
                    });
                    x += w;
                }
                if (m_extra_authors > 0)
                {
                    m_extra_authors_pos = wxPoint(x + FromDIP(4), y);
                }
                y += body_lh + FromDIP(3);
            }

            // 3. Series line (1 ellipsized line).
            m_series_y = y;
            if (!m_series_name.empty())
            {
                dc.SetFont(small_font());
                const int      small_lh = dc.GetCharHeight() + FromDIP(2);
                const wxString prefix   = _("Series:") + " ";
                const wxString suffix   = m_series_num > 0 ? wxString::Format(" #%u", m_series_num) : wxString{};
                const int      pw       = dc.GetTextExtent(prefix).x;
                const int      sw       = dc.GetTextExtent(suffix).x;
                const wxString sname    = ellipsize_text(dc, from_utf8(m_series_name), std::max(FromDIP(30), avail_w - pw - sw));
                const int      nw       = dc.GetTextExtent(sname).x;

                m_links.push_back(link_hit{
                    .rect     = wxRect(pw, y, nw, small_lh),
                    .text_pos = wxPoint(pw, y),
                    .label    = sname,
                    .action   = "series:" + m_series_name,
                    .is_chip  = false,
                });
                m_series_prefix   = prefix;
                m_series_suffix   = suffix;
                m_series_suffix_x = pw + nw;
                y += small_lh + FromDIP(3);
            }

            // 4. Meta strip + gold rating stars + optional Deleted badge (wrapping cleanly if narrow).
            dc.SetFont(small_font());
            const int meta_lh = dc.GetCharHeight() + FromDIP(4);
            int       mx      = 0;
            bool      has_meta_row{};

            m_drawn_meta_line.clear();
            m_has_stars    = false;
            m_deleted_rect = wxRect{};

            if (!m_meta_line.empty())
            {
                m_drawn_meta_line = ellipsize_text(dc, m_meta_line, avail_w);
                m_meta_text_pos   = wxPoint(0, y);
                mx                = dc.GetTextExtent(m_drawn_meta_line).x + FromDIP(8);
                has_meta_row      = true;
            }
            if (m_rate >= 0)
            {
                const wxString star_on  = wxString::FromUTF8("\xE2\x98\x85");
                const wxString star_off = wxString::FromUTF8("\xE2\x98\x86");
                m_star_step             = std::max(dc.GetTextExtent(star_on).x, dc.GetTextExtent(star_off).x);
                const int stars_w       = m_star_step * 5;
                if (mx > 0 && mx + stars_w > avail_w)
                {
                    mx = 0;
                    y += meta_lh;
                }
                m_stars_pos  = wxPoint(mx, y);
                m_has_stars  = true;
                mx += stars_w + FromDIP(8);
                has_meta_row = true;
            }
            if (m_is_deleted)
            {
                m_deleted_label = wxGETTEXT_IN_CONTEXT("book status", "Deleted");
                const wxSize dsz = dc.GetTextExtent(m_deleted_label);
                const int    dw  = dsz.x + FromDIP(10);
                const int    dh  = dsz.y + FromDIP(2);
                if (mx > 0 && mx + dw > avail_w)
                {
                    mx = 0;
                    y += meta_lh;
                }
                m_deleted_rect     = wxRect(mx, y - FromDIP(1), dw, dh);
                m_deleted_text_pos = wxPoint(m_deleted_rect.x + FromDIP(5), m_deleted_rect.y + FromDIP(1));
                has_meta_row       = true;
            }
            if (has_meta_row)
            {
                y += meta_lh + FromDIP(4);
            }

            // 5. Tactile clickable genre pill chips (max 4, wrapping "+N" cleanly if needed).
            m_extra_genres_text = m_extra_genres > 0 ? wxString::Format("+%zu", m_extra_genres) : wxString{};
            if (!m_genres.empty())
            {
                const int char_h   = dc.GetCharHeight();
                const int chip_h   = char_h + FromDIP(6);
                const int chip_pad = FromDIP(12);
                const int gap_x    = FromDIP(5);
                const int gap_y    = FromDIP(4);
                int       cx       = 0;
                int       cy       = y;
                for (const auto& g : m_genres)
                {
                    const wxString display = genre_display_label(g);
                    const wxString label   = ellipsize_text(dc, display, std::max(FromDIP(40), avail_w - chip_pad));
                    const wxSize   tsz     = dc.GetTextExtent(label);
                    const int      cw      = tsz.x + chip_pad;
                    if (cx > 0 && cx + cw > avail_w)
                    {
                        cx = 0;
                        cy += chip_h + gap_y;
                    }
                    const wxString raw_code = from_utf8(g);
                    const wxString tip = (display != raw_code) ? wxString::Format("%s (%s)", display, raw_code) : raw_code;
                    m_links.push_back(link_hit{
                        .rect     = wxRect(cx, cy, cw, chip_h),
                        .text_pos = wxPoint(cx + (cw - tsz.x) / 2, cy + (chip_h - tsz.y) / 2),
                        .label    = label,
                        .tooltip  = tip,
                        .action   = "genre:" + g,
                        .is_chip  = true,
                    });
                    cx += cw + gap_x;
                }
                if (m_extra_genres > 0)
                {
                    const int extra_gw = dc.GetTextExtent(m_extra_genres_text).x;
                    if (cx > 0 && cx + extra_gw > avail_w)
                    {
                        cx = 0;
                        cy += chip_h + gap_y;
                    }
                    m_extra_genres_pos = wxPoint(cx, cy + (chip_h - char_h) / 2);
                }
                y = cy + chip_h + FromDIP(2);
            }

            return y;
        }

        void on_paint(wxPaintEvent&)
        {
            wxAutoBufferedPaintDC dc{this};
            const wxSize          sz = GetClientSize();
            if (sz.x <= 0 || sz.y <= 0)
            {
                return;
            }

            if (m_has_book && sz.x > 20 && sz.x != m_layout_width)
            {
                const int needed = compute_geometry(sz.x);
                if (needed != m_content_height)
                {
                    schedule_height_update(needed);
                }
            }

            std::unique_ptr<wxGraphicsContext> gc{wxGraphicsContext::Create(dc)};
            if (!gc)
            {
                dc.SetBrush(wxBrush(m_palette.inspector_bg));
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.DrawRectangle(wxRect(wxPoint(0, 0), sz));
                return;
            }

            // Paint exclusively through wxGraphicsContext (zero GDI/GDI+ interleaving on MSW).
            gc->SetBrush(wxBrush(m_palette.inspector_bg));
            gc->SetPen(*wxTRANSPARENT_PEN);
            gc->DrawRectangle(0, 0, sz.x, sz.y);

            if (!m_has_book)
            {
                return;
            }

            const wxFont tfont = title_font();
            const wxFont bfont = GetFont();
            const wxFont sfont = small_font();

            // 1. Title lines.
            gc->SetFont(tfont, m_palette.inspector_text);
            int y = FromDIP(2);
            for (const auto& line : m_title_lines)
            {
                gc->DrawText(line, 0, y);
                y += m_title_lh;
            }

            // 2. Unknown author fallback or "+N".
            gc->SetFont(bfont, m_palette.inspector_muted);
            if (m_authors.empty())
            {
                gc->DrawText(_("Unknown author"), 0, m_authors_y);
            }
            else if (m_extra_authors > 0)
            {
                gc->DrawText(m_extra_authors_text, m_extra_authors_pos.x, m_extra_authors_pos.y);
            }

            // 3. Series prefix & suffix.
            if (!m_series_name.empty())
            {
                gc->SetFont(sfont, m_palette.inspector_muted);
                gc->DrawText(m_series_prefix, 0, m_series_y);
                if (!m_series_suffix.empty())
                {
                    gc->DrawText(m_series_suffix, m_series_suffix_x, m_series_y);
                }
            }

            // 4. Meta strip + gold stars + Deleted pill.
            if (!m_drawn_meta_line.empty())
            {
                gc->SetFont(sfont, m_palette.inspector_muted);
                gc->DrawText(m_drawn_meta_line, m_meta_text_pos.x, m_meta_text_pos.y);
            }
            if (m_has_stars)
            {
                const int       filled   = std::clamp(static_cast<int>(m_rate), 0, 5);
                const wxString  star_on  = wxString::FromUTF8("\xE2\x98\x85");
                const wxString  star_off = wxString::FromUTF8("\xE2\x98\x86");
                int             sx       = m_stars_pos.x;
                for (int i = 0; i < 5; ++i)
                {
                    gc->SetFont(sfont, i < filled ? m_palette.star_filled : m_palette.star_empty);
                    gc->DrawText(i < filled ? star_on : star_off, sx, m_stars_pos.y);
                    sx += m_star_step;
                }
            }
            if (!m_deleted_rect.IsEmpty())
            {
                gc->SetBrush(wxBrush(m_palette.deleted_badge_bg));
                gc->SetPen(*wxTRANSPARENT_PEN);
                gc->DrawRoundedRectangle(m_deleted_rect.x,
                                         m_deleted_rect.y,
                                         m_deleted_rect.width,
                                         m_deleted_rect.height,
                                         FromDIP(4));
                gc->SetFont(sfont, m_palette.deleted_badge_fg);
                gc->DrawText(m_deleted_label, m_deleted_text_pos.x, m_deleted_text_pos.y);
            }

            // 5. All clickable links and tactile chips.
            for (size_t i = 0; i < m_links.size(); ++i)
            {
                const auto& item  = m_links[i];
                const bool  hover = static_cast<int>(i) == m_hover_idx;

                if (item.is_chip)
                {
                    const wxColour top = hover ? m_palette.btn_hover_top : m_palette.chip_top;
                    const wxColour bot = hover ? m_palette.btn_hover_bottom : m_palette.chip_bottom;
                    draw_vertical_3stop_gradient(*gc, item.rect, top, blend_mid(top, bot), bot, item.rect.height / 2.0);
                    gc->SetBrush(*wxTRANSPARENT_BRUSH);
                    gc->SetPen(wxPen(m_palette.chip_border, 1));
                    gc->DrawRoundedRectangle(item.rect.x + 0.5,
                                             item.rect.y + 0.5,
                                             item.rect.width - 1.0,
                                             item.rect.height - 1.0,
                                             item.rect.height / 2.0);
                    gc->SetFont(sfont, m_palette.chip_text);
                    gc->DrawText(item.label, item.text_pos.x, item.text_pos.y);
                }
                else
                {
                    wxFont f = item.action.starts_with("series:") ? sfont : bfont;
                    if (hover)
                    {
                        f.SetUnderlined(true);
                    }
                    gc->SetFont(f, m_palette.inspector_link);
                    gc->DrawText(item.label, item.text_pos.x, item.text_pos.y);

                    // Draw comma after non-last author if next author is on the same row.
                    if (item.action.starts_with("author:") && i + 1 < m_links.size()
                        && m_links[i + 1].action.starts_with("author:") && m_links[i + 1].rect.y == item.rect.y)
                    {
                        gc->SetFont(bfont, m_palette.inspector_muted);
                        gc->DrawText(",", item.rect.GetRight() + 1, item.rect.y);
                    }
                }
            }

            if (m_extra_genres > 0)
            {
                gc->SetFont(sfont, m_palette.inspector_muted);
                gc->DrawText(m_extra_genres_text, m_extra_genres_pos.x, m_extra_genres_pos.y);
            }
        }

        int hit_test(const wxPoint& pt) const
        {
            for (size_t i = 0; i < m_links.size(); ++i)
            {
                if (m_links[i].rect.Contains(pt))
                {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        void on_motion(wxMouseEvent& event)
        {
            const int idx = hit_test(event.GetPosition());
            if (idx != m_hover_idx)
            {
                m_hover_idx = idx;
                SetCursor(idx >= 0 ? wxCursor(wxCURSOR_HAND) : wxNullCursor);
                if (idx >= 0 && static_cast<size_t>(idx) < m_links.size() && !m_links[static_cast<size_t>(idx)].tooltip.empty())
                {
                    SetToolTip(m_links[static_cast<size_t>(idx)].tooltip);
                }
                else
                {
                    UnsetToolTip();
                }
                Refresh(false);
            }
        }

        void on_leave(wxMouseEvent&)
        {
            if (m_hover_idx != -1)
            {
                m_hover_idx = -1;
                SetCursor(wxNullCursor);
                UnsetToolTip();
                Refresh(false);
            }
        }

        void on_left_down(wxMouseEvent& event)
        {
            m_pressed_idx = hit_test(event.GetPosition());
            if (m_pressed_idx >= 0 && !HasCapture())
            {
                CaptureMouse();
            }
        }

        void on_left_up(wxMouseEvent& event)
        {
            const int was = m_pressed_idx;
            m_pressed_idx = -1;
            if (HasCapture())
            {
                ReleaseMouse();
            }
            const int idx = hit_test(event.GetPosition());
            if (was >= 0 && idx == was && static_cast<size_t>(idx) < m_links.size())
            {
                wxCommandEvent ev(EVT_HERO_LINK_CLICK, GetParent()->GetId());
                ev.SetEventObject(GetParent());
                ev.SetString(from_utf8(m_links[static_cast<size_t>(idx)].action));
                GetParent()->ProcessWindowEvent(ev);
            }
        }

        void on_capture_lost(wxMouseCaptureLostEvent&)
        {
            m_pressed_idx = -1;
            m_hover_idx   = -1;
            SetCursor(wxNullCursor);
            Refresh(false);
        }

        theme_palette            m_palette{make_theme_palette(false)};
        bool                     m_has_book{};
        wxString                 m_title;
        std::vector<wxString>    m_title_lines;
        int                      m_title_lh{};
        std::vector<std::string> m_authors;
        size_t                   m_extra_authors{};
        wxString                 m_extra_authors_text;
        wxPoint                  m_extra_authors_pos;
        std::string              m_series_name;
        uint32_t                 m_series_num{};
        wxString                 m_series_prefix;
        wxString                 m_series_suffix;
        int                      m_series_suffix_x{};
        wxString                 m_meta_line;
        wxString                 m_drawn_meta_line;
        wxPoint                  m_meta_text_pos;
        int32_t                  m_rate{-1};
        bool                     m_has_stars{};
        wxPoint                  m_stars_pos;
        int                      m_star_step{};
        bool                     m_is_deleted{};
        wxString                 m_deleted_label;
        wxRect                   m_deleted_rect;
        wxPoint                  m_deleted_text_pos;
        std::vector<std::string> m_genres;
        size_t                   m_extra_genres{};
        wxString                 m_extra_genres_text;
        wxPoint                  m_extra_genres_pos;

        int                   m_authors_y{};
        int                   m_series_y{};
        int                   m_layout_width{};
        int                   m_content_height{};
        int                   m_pending_height{};
        bool                  m_height_layout_pending{};
        int                   m_hover_idx{-1};
        int                   m_pressed_idx{-1};
        std::vector<link_hit> m_links;
    };

    BookHeroPanel::BookHeroPanel(wxWindow* parent) :
        wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
    {
        auto* sizer = new wxBoxSizer(wxHORIZONTAL);

        m_cover = new CoverCanvas(this);
        m_cover->Hide();
        m_meta = new MetaView(this);

        sizer->Add(m_cover, 0, wxALIGN_TOP | wxRIGHT, FromDIP(10));
        sizer->Add(m_meta, 1, wxEXPAND);

        auto* outer = new wxBoxSizer(wxVERTICAL);
        outer->Add(sizer, 1, wxEXPAND | wxALL, FromDIP(12));
        SetSizer(outer);
    }

    void BookHeroPanel::apply_theme(const theme_palette& palette)
    {
        SetBackgroundColour(palette.inspector_bg);
        m_cover->apply_theme(palette);
        m_meta->apply_theme(palette);
        Refresh(false);
    }

    BookHeroPanel::display_state BookHeroPanel::set_book(const litrealm::book_item& book)
    {
        return m_meta->set_book(book);
    }

    void BookHeroPanel::update_cover_visibility(const bool visible)
    {
        if (m_cover->IsShown() == visible)
        {
            return;
        }
        m_cover->Show(visible);
        Layout();
        m_meta->relayout_for_width(m_meta->GetClientSize().x);
        if (auto* parent = GetParent())
        {
            parent->Layout();
        }
    }

    bool BookHeroPanel::set_cover(const litrealm::book_item::book_id book_id, const std::span<const std::byte> bytes)
    {
        const bool ok = m_cover->set_cover(book_id, bytes);
        update_cover_visibility(ok);
        return ok;
    }

    void BookHeroPanel::clear_cover()
    {
        m_cover->clear();
        update_cover_visibility(false);
    }

    void BookHeroPanel::clear_cover_cache()
    {
        m_cover->clear_cache();
        update_cover_visibility(false);
    }

    void BookHeroPanel::clear()
    {
        m_cover->clear();
        m_cover->Hide();
        m_meta->clear();
    }
}
