#include "pch.hpp"

#include "ui/Theme.hpp"

#include "books_common.hpp"

#include <wx/settings.h>

#include <algorithm>
#include <charconv>

namespace ui
{
    namespace
    {
        bool ascii_equal_ci(const std::string_view a, const std::string_view b) noexcept
        {
            if (a.size() != b.size())
            {
                return false;
            }
            for (size_t i = 0; i < a.size(); ++i)
            {
                const unsigned char ca = static_cast<unsigned char>(a[i]);
                const unsigned char cb = static_cast<unsigned char>(b[i]);
                const unsigned char la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca - 'A' + 'a') : ca;
                const unsigned char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb - 'A' + 'a') : cb;
                if (la != lb)
                {
                    return false;
                }
            }
            return true;
        }
    }

    theme_mode parse_theme_mode(const std::string_view key) noexcept
    {
        if (ascii_equal_ci(key, "light"))
        {
            return theme_mode::light;
        }
        if (ascii_equal_ci(key, "dark"))
        {
            return theme_mode::dark;
        }
        return theme_mode::system;
    }

    std::string_view theme_mode_key(const theme_mode mode) noexcept
    {
        switch (mode)
        {
        case theme_mode::light:
            return "light";
        case theme_mode::dark:
            return "dark";
        case theme_mode::system:
            return "system";
        }
        return "system";
    }

    bool resolve_is_dark(const theme_mode mode, const bool system_dark) noexcept
    {
        switch (mode)
        {
        case theme_mode::light:
            return false;
        case theme_mode::dark:
            return true;
        case theme_mode::system:
            return system_dark;
        }
        return system_dark;
    }

    bool detect_system_dark()
    {
        const wxSystemAppearance appearance = wxSystemSettings::GetAppearance();
        if (appearance.AreAppsDark() || appearance.IsDark())
        {
            return true;
        }
        return wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW).GetLuminance() < 0.5;
    }

    void apply_app_appearance(const theme_mode mode)
    {
        if (!wxTheApp)
        {
            return;
        }

        wxApp::Appearance appearance = wxApp::Appearance::System;
        switch (mode)
        {
        case theme_mode::light:
            appearance = wxApp::Appearance::Light;
            break;
        case theme_mode::dark:
            appearance = wxApp::Appearance::Dark;
            break;
        case theme_mode::system:
            appearance = wxApp::Appearance::System;
            break;
        }
        wxTheApp->SetAppearance(appearance);
    }

    theme_palette make_theme_palette(const bool is_dark)
    {
        theme_palette p{};
        p.is_dark = is_dark;

        if (is_dark)
        {
            p.toolbar_top         = wxColour(0x47, 0x49, 0x50);
            p.toolbar_mid         = wxColour(0x35, 0x37, 0x3D);
            p.toolbar_bottom      = wxColour(0x2B, 0x2D, 0x32);
            p.toolbar_highlight   = wxColour(0xFF, 0xFF, 0xFF, 0x28);
            p.toolbar_border      = wxColour(0x17, 0x18, 0x1B);

            p.status_top          = wxColour(0x39, 0x3B, 0x41);
            p.status_bottom       = wxColour(0x2A, 0x2C, 0x31);
            p.status_text         = wxColour(0xB8, 0xBD, 0xC6);

            p.btn_top             = wxColour(0x56, 0x58, 0x60);
            p.btn_mid             = wxColour(0x43, 0x45, 0x4C);
            p.btn_bottom          = wxColour(0x3A, 0x3C, 0x42);
            p.btn_hover_top       = wxColour(0x60, 0x62, 0x6B);
            p.btn_hover_bottom    = wxColour(0x43, 0x45, 0x4D);
            p.btn_press_top       = wxColour(0x2F, 0x31, 0x36);
            p.btn_press_bottom    = wxColour(0x3C, 0x3E, 0x44);
            p.btn_border          = wxColour(0x1E, 0x20, 0x24);
            p.btn_highlight       = wxColour(0xFF, 0xFF, 0xFF, 0x24);
            p.btn_text            = wxColour(0xEC, 0xEE, 0xF2);
            p.btn_disabled_text   = wxColour(0x7E, 0x82, 0x8C);

            p.accent_top          = wxColour(0x33, 0x6F, 0xD1);
            p.accent_bottom       = wxColour(0x1D, 0x54, 0xB8);
            p.accent_hover_top    = wxColour(0x39, 0x74, 0xD4);
            p.accent_hover_bottom = wxColour(0x24, 0x5D, 0xC2);
            p.accent_press_top    = wxColour(0x1B, 0x4C, 0xA6);
            p.accent_press_bottom = wxColour(0x2C, 0x65, 0xC2);
            p.accent_border       = wxColour(0x18, 0x3F, 0x85);
            p.accent_text         = wxColour(0xFF, 0xFF, 0xFF);
            p.focus_ring          = wxColour(0x5A, 0x9E, 0xFF, 0xC0);

            p.search_bg           = wxColour(0x1E, 0x20, 0x24);
            p.search_border       = wxColour(0x15, 0x16, 0x19);
            p.search_inner_shadow = wxColour(0x00, 0x00, 0x00, 0x70);
            p.search_text         = wxColour(0xE8, 0xEA, 0xED);
            p.search_placeholder  = wxColour(0x8E, 0x93, 0x9E);
            p.search_selection_bg = wxColour(0x2B, 0x6C, 0xD8);
            p.search_selection_fg = wxColour(0xFF, 0xFF, 0xFF);

            p.list_bg             = wxColour(0x1D, 0x1F, 0x23);
            p.list_zebra          = wxColour(0x23, 0x26, 0x2B);
            p.list_text           = wxColour(0xDC, 0xDF, 0xE5);
            p.list_deleted_text   = wxColour(0x88, 0x8D, 0x98);
            p.list_header_bg      = wxColour(0x33, 0x35, 0x3B);
            p.list_header_text    = wxColour(0xC8, 0xCC, 0xD4);

            p.split_line          = wxColour(0x14, 0x15, 0x18);
            p.inspector_bg        = wxColour(0x26, 0x25, 0x23);
            p.inspector_text      = wxColour(0xE7, 0xE4, 0xDD);
            p.inspector_muted     = wxColour(0xA1, 0x9C, 0x91);
            p.inspector_link      = wxColour(0x6C, 0xB0, 0xFF);
            p.inspector_divider   = wxColour(0x3B, 0x39, 0x35);

            p.chip_top            = wxColour(0x3A, 0x38, 0x35);
            p.chip_bottom         = wxColour(0x2F, 0x2D, 0x2B);
            p.chip_border         = wxColour(0x4E, 0x4B, 0x46);
            p.chip_text           = wxColour(0xD5, 0xCF, 0xC3);
            p.star_filled         = wxColour(0xF0, 0xB4, 0x43);
            p.star_empty          = wxColour(0x55, 0x51, 0x4A);
            p.deleted_badge_bg    = wxColour(0x5A, 0x27, 0x27);
            p.deleted_badge_fg    = wxColour(0xFF, 0xB4, 0xB4);

            p.banner_bg           = wxColour(0x27, 0x34, 0x46);
            p.banner_border       = wxColour(0x39, 0x4E, 0x6B);
            p.banner_text         = wxColour(0xE2, 0xEC, 0xFA);
        }
        else
        {
            p.toolbar_top         = wxColour(0xF3, 0xF3, 0xF5);
            p.toolbar_mid         = wxColour(0xDF, 0xDF, 0xE3);
            p.toolbar_bottom      = wxColour(0xCE, 0xCE, 0xD4);
            p.toolbar_highlight   = wxColour(0xFF, 0xFF, 0xFF, 0xDC);
            p.toolbar_border      = wxColour(0x9A, 0x9A, 0xA2);

            p.status_top          = wxColour(0xE9, 0xE9, 0xED);
            p.status_bottom       = wxColour(0xD4, 0xD4, 0xDA);
            p.status_text         = wxColour(0x40, 0x43, 0x4B);

            p.btn_top             = wxColour(0xFF, 0xFF, 0xFF);
            p.btn_mid             = wxColour(0xEF, 0xEF, 0xF1);
            p.btn_bottom          = wxColour(0xDF, 0xDF, 0xE4);
            p.btn_hover_top       = wxColour(0xFF, 0xFF, 0xFF);
            p.btn_hover_bottom    = wxColour(0xE8, 0xE9, 0xEE);
            p.btn_press_top       = wxColour(0xCE, 0xCF, 0xD5);
            p.btn_press_bottom    = wxColour(0xDE, 0xDF, 0xE4);
            p.btn_border          = wxColour(0x9F, 0x9F, 0xA8);
            p.btn_highlight       = wxColour(0xFF, 0xFF, 0xFF, 0xE6);
            p.btn_text            = wxColour(0x24, 0x26, 0x2B);
            p.btn_disabled_text   = wxColour(0x96, 0x99, 0xA2);

            p.accent_top          = wxColour(0x34, 0x70, 0xD2);
            p.accent_bottom       = wxColour(0x1E, 0x56, 0xBC);
            p.accent_hover_top    = wxColour(0x39, 0x74, 0xD4);
            p.accent_hover_bottom = wxColour(0x25, 0x60, 0xC6);
            p.accent_press_top    = wxColour(0x1B, 0x4F, 0xAC);
            p.accent_press_bottom = wxColour(0x2D, 0x66, 0xC6);
            p.accent_border       = wxColour(0x1E, 0x52, 0xA8);
            p.accent_text         = wxColour(0xFF, 0xFF, 0xFF);
            p.focus_ring          = wxColour(0x3B, 0x82, 0xF6, 0xC8);

            p.search_bg           = wxColour(0xFF, 0xFF, 0xFF);
            p.search_border       = wxColour(0x94, 0x94, 0x9E);
            p.search_inner_shadow = wxColour(0x00, 0x00, 0x00, 0x2E);
            p.search_text         = wxColour(0x1F, 0x22, 0x28);
            p.search_placeholder  = wxColour(0x6A, 0x6F, 0x7A);
            p.search_selection_bg = wxColour(0x2A, 0x6C, 0xD8);
            p.search_selection_fg = wxColour(0xFF, 0xFF, 0xFF);

            p.list_bg             = wxColour(0xFF, 0xFF, 0xFF);
            p.list_zebra          = wxColour(0xF2, 0xF5, 0xFA);
            p.list_text           = wxColour(0x1D, 0x20, 0x26);
            p.list_deleted_text   = wxColour(0x63, 0x69, 0x75);
            p.list_header_bg      = wxColour(0xEE, 0xEF, 0xF3);
            p.list_header_text    = wxColour(0x3B, 0x3E, 0x46);

            p.split_line          = wxColour(0xB6, 0xB4, 0xAD);
            p.inspector_bg        = wxColour(0xF6, 0xF2, 0xE9);
            p.inspector_text      = wxColour(0x26, 0x22, 0x1C);
            p.inspector_muted     = wxColour(0x6F, 0x67, 0x5B);
            p.inspector_link      = wxColour(0x1C, 0x5F, 0xC4);
            p.inspector_divider   = wxColour(0xDC, 0xD5, 0xC7);

            p.chip_top            = wxColour(0xFD, 0xFB, 0xF6);
            p.chip_bottom         = wxColour(0xEC, 0xE5, 0xD8);
            p.chip_border         = wxColour(0xCE, 0xC4, 0xB2);
            p.chip_text           = wxColour(0x4A, 0x41, 0x34);
            p.star_filled         = wxColour(0xD4, 0x8D, 0x12);
            p.star_empty          = wxColour(0xD2, 0xC9, 0xB8);
            p.deleted_badge_bg    = wxColour(0xF6, 0xD6, 0xD6);
            p.deleted_badge_fg    = wxColour(0x8C, 0x23, 0x23);

            p.banner_bg           = wxColour(0xE8, 0xF1, 0xFC);
            p.banner_border       = wxColour(0xB8, 0xCE, 0xEB);
            p.banner_text         = wxColour(0x1D, 0x37, 0x5A);
        }

        return p;
    }

    double_click_action parse_double_click_action(const std::string_view key) noexcept
    {
        if (ascii_equal_ci(key, "open"))
        {
            return double_click_action::open;
        }
        return double_click_action::save;
    }

    std::string_view double_click_action_key(const double_click_action action) noexcept
    {
        return action == double_click_action::open ? "open" : "save";
    }

    book_filter_mode parse_book_filter_mode(const std::string_view key) noexcept
    {
        if (ascii_equal_ci(key, "all"))
        {
            return book_filter_mode::all;
        }
        if (ascii_equal_ci(key, "deleted"))
        {
            return book_filter_mode::deleted;
        }
        return book_filter_mode::active;
    }

    std::string_view book_filter_mode_key(const book_filter_mode mode) noexcept
    {
        switch (mode)
        {
        case book_filter_mode::all:
            return "all";
        case book_filter_mode::deleted:
            return "deleted";
        case book_filter_mode::active:
            return "active";
        }
        return "active";
    }

    book_filter_mode migrate_legacy_book_filter(const std::optional<bool> legacy_show_deleted,
                                                const std::string_view    raw_filter) noexcept
    {
        if (legacy_show_deleted.has_value() && !*legacy_show_deleted)
        {
            // Legacy MainFrame forced active whenever view/show_deleted was 0.
            return book_filter_mode::active;
        }
        if (!raw_filter.empty())
        {
            return parse_book_filter_mode(raw_filter);
        }
        if (legacy_show_deleted.has_value() && *legacy_show_deleted)
        {
            return book_filter_mode::all;
        }
        return book_filter_mode::active;
    }

    std::array<int, 6> normalize_column_shares(const std::span<const int, 6> raw) noexcept
    {
        std::array<int, 6> out{};
        long long          sum = 0;

        for (size_t i = 0; i < 6; ++i)
        {
            out[i] = std::max(min_column_share, raw[i]);
            sum += static_cast<long long>(out[i]);
        }

        if (sum <= 0)
        {
            return default_column_shares;
        }

        int scaled_sum = 0;
        for (size_t i = 0; i < 6; ++i)
        {
            out[i] = std::max(min_column_share, static_cast<int>(static_cast<long long>(out[i]) * column_shares_total / sum));
            scaled_sum += out[i];
        }

        // Absorb rounding difference into the widest column (never pushing any column below min_column_share).
        int diff = column_shares_total - scaled_sum;
        while (diff != 0)
        {
            auto it = std::ranges::max_element(out);
            if (diff < 0 && *it <= min_column_share)
            {
                break;
            }
            const int step = diff > 0 ? diff : -std::min(-diff, *it - min_column_share);
            *it += step;
            diff -= step;
        }

        return out;
    }

    std::optional<std::array<int, 6>> parse_column_shares(const std::string_view encoded) noexcept
    {
        std::array<int, 6> values{};
        size_t             idx = 0;
        size_t             pos = 0;

        while (pos <= encoded.size() && idx < 6)
        {
            const size_t next = encoded.find(',', pos);
            const auto   part = encoded.substr(pos, next == std::string_view::npos ? encoded.size() - pos : next - pos);
            int          val  = 0;
            const auto   res  = std::from_chars(part.data(), part.data() + part.size(), val);
            if (res.ec != std::errc{} || res.ptr != part.data() + part.size() || val <= 0)
            {
                return std::nullopt;
            }
            values[idx++] = val;
            if (next == std::string_view::npos)
            {
                pos = encoded.size() + 1;
                break;
            }
            pos = next + 1;
        }

        if (idx != 6 || pos <= encoded.size())
        {
            return std::nullopt;
        }

        return normalize_column_shares(values);
    }

    std::string format_column_shares(const std::span<const int, 6> shares)
    {
        const auto norm = normalize_column_shares(shares);
        return std::format("{},{},{},{},{},{}", norm[0], norm[1], norm[2], norm[3], norm[4], norm[5]);
    }

    std::vector<int> normalize_column_shares_vec(const std::span<const int> raw)
    {
        if (raw.empty())
        {
            return {};
        }

        const int        effective_min = std::min(min_column_share, std::max(1, column_shares_total / static_cast<int>(raw.size())));
        std::vector<int> out(raw.size(), effective_min);
        long long        sum = 0;

        for (size_t i = 0; i < raw.size(); ++i)
        {
            out[i] = std::max(effective_min, raw[i]);
            sum += static_cast<long long>(out[i]);
        }

        if (sum <= 0)
        {
            const int even = std::max(1, column_shares_total / static_cast<int>(raw.size()));
            std::ranges::fill(out, even);
            out.front() += column_shares_total - even * static_cast<int>(raw.size());
            return out;
        }

        int scaled_sum = 0;
        for (size_t i = 0; i < raw.size(); ++i)
        {
            out[i] = std::max(effective_min, static_cast<int>(static_cast<long long>(out[i]) * column_shares_total / sum));
            scaled_sum += out[i];
        }

        int diff = column_shares_total - scaled_sum;
        while (diff != 0)
        {
            auto it = std::ranges::max_element(out);
            if (diff < 0 && *it <= effective_min)
            {
                break;
            }
            const int step = diff > 0 ? diff : -std::min(-diff, *it - effective_min);
            *it += step;
            diff -= step;
        }

        return out;
    }

    std::optional<std::array<int, 10>> parse_column_shares_v2(const std::string_view encoded) noexcept
    {
        std::array<int, 10> values = default_all_column_shares;
        size_t              idx    = 0;
        size_t              pos    = 0;

        while (pos <= encoded.size() && idx < values.size())
        {
            const size_t next = encoded.find(',', pos);
            const auto   part = encoded.substr(pos, next == std::string_view::npos ? encoded.size() - pos : next - pos);
            int          val  = 0;
            const auto   res  = std::from_chars(part.data(), part.data() + part.size(), val);
            if (res.ec != std::errc{} || res.ptr != part.data() + part.size() || val <= 0)
            {
                return std::nullopt;
            }
            values[idx++] = std::clamp(val, min_column_share, 5000);
            if (next == std::string_view::npos)
            {
                pos = encoded.size() + 1;
                break;
            }
            pos = next + 1;
        }

        if (idx != values.size() || pos <= encoded.size())
        {
            return std::nullopt;
        }

        return values;
    }

    std::string format_column_shares_v2(const std::array<int, 10>& shares)
    {
        return std::format("{},{},{},{},{},{},{},{},{},{}",
                           shares[0], shares[1], shares[2], shares[3], shares[4],
                           shares[5], shares[6], shares[7], shares[8], shares[9]);
    }

    std::string format_recent_library_label(const std::filesystem::path& path)
    {
        const std::string file = litrealm::path_to_utf8(path.filename());
        if (file.empty())
        {
            return litrealm::path_to_utf8(path);
        }

        const auto        parent      = path.parent_path();
        std::string       parent_part = litrealm::path_to_utf8(parent.filename());
        if (parent_part.empty())
        {
            parent_part = litrealm::path_to_utf8(parent);
        }

        if (parent_part.empty())
        {
            return file;
        }

        return file + " (" + parent_part + ")";
    }
}
