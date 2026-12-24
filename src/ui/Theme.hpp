#pragma once

#include "pch.hpp"

#include <array>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ui
{
    enum class theme_mode
    {
        system,
        light,
        dark,
    };

    enum class double_click_action
    {
        save,
        open,
    };

    enum class book_filter_mode
    {
        active,
        all,
        deleted,
    };

    inline constexpr std::array<int, 6>  default_column_shares{233, 360, 190, 64, 58, 95};
    inline constexpr std::array<int, 10> default_all_column_shares{170, 269, 139, 46, 42, 69, 47, 51, 102, 65};
    inline constexpr int                 column_shares_total = 1000;
    inline constexpr int                 min_column_share    = 30;

    // Classic OS X Snow Leopard / Mavericks / early iBooks (Variant A) color palette.
    struct theme_palette
    {
        bool is_dark{};

        // Unified toolbar & status bar brushed metallic / graphite chrome.
        wxColour toolbar_top;
        wxColour toolbar_mid;
        wxColour toolbar_bottom;
        wxColour toolbar_highlight;
        wxColour toolbar_border;

        wxColour status_top;
        wxColour status_bottom;
        wxColour status_text;

        // Beveled tactile buttons & segmented control.
        wxColour btn_top;
        wxColour btn_mid;
        wxColour btn_bottom;
        wxColour btn_hover_top;
        wxColour btn_hover_bottom;
        wxColour btn_press_top;
        wxColour btn_press_bottom;
        wxColour btn_border;
        wxColour btn_highlight;
        wxColour btn_text;
        wxColour btn_disabled_text;

        // Primary Aqua blue accent gradient (active segment, primary Save button, focus ring).
        wxColour accent_top;
        wxColour accent_bottom;
        wxColour accent_hover_top;
        wxColour accent_hover_bottom;
        wxColour accent_press_top;
        wxColour accent_press_bottom;
        wxColour accent_border;
        wxColour accent_text;
        wxColour focus_ring;

        // Recessed capsule search field.
        wxColour search_bg;
        wxColour search_border;
        wxColour search_inner_shadow;
        wxColour search_text;
        wxColour search_placeholder;
        wxColour search_selection_bg;
        wxColour search_selection_fg;

        // Book list (Finder-style subtle zebra striping).
        wxColour list_bg;
        wxColour list_zebra;
        wxColour list_text;
        wxColour list_deleted_text;
        wxColour list_header_bg;
        wxColour list_header_text;

        // Splitter hairline & warm paper / deep slate inspector.
        wxColour split_line;
        wxColour inspector_bg;
        wxColour inspector_text;
        wxColour inspector_muted;
        wxColour inspector_link;
        wxColour inspector_divider;

        // Genre chips, star ratings, deleted badge, and non-blocking banner.
        wxColour chip_top;
        wxColour chip_bottom;
        wxColour chip_border;
        wxColour chip_text;
        wxColour star_filled;
        wxColour star_empty;
        wxColour deleted_badge_bg;
        wxColour deleted_badge_fg;

        wxColour banner_bg;
        wxColour banner_border;
        wxColour banner_text;
    };

    [[nodiscard]] theme_mode          parse_theme_mode(std::string_view key) noexcept;
    [[nodiscard]] std::string_view    theme_mode_key(theme_mode mode) noexcept;
    [[nodiscard]] bool                resolve_is_dark(theme_mode mode, bool system_dark) noexcept;
    [[nodiscard]] bool                detect_system_dark();
    void                              apply_app_appearance(theme_mode mode);
    [[nodiscard]] theme_palette       make_theme_palette(bool is_dark);

    [[nodiscard]] double_click_action parse_double_click_action(std::string_view key) noexcept;
    [[nodiscard]] std::string_view    double_click_action_key(double_click_action action) noexcept;

    [[nodiscard]] book_filter_mode    parse_book_filter_mode(std::string_view key) noexcept;
    [[nodiscard]] std::string_view    book_filter_mode_key(book_filter_mode mode) noexcept;
    [[nodiscard]] book_filter_mode    migrate_legacy_book_filter(std::optional<bool> legacy_show_deleted,
                                                                 std::string_view    raw_filter) noexcept;

    [[nodiscard]] std::array<int, 6>  normalize_column_shares(std::span<const int, 6> raw) noexcept;
    [[nodiscard]] std::optional<std::array<int, 6>> parse_column_shares(std::string_view encoded) noexcept;
    [[nodiscard]] std::string         format_column_shares(std::span<const int, 6> shares);

    [[nodiscard]] std::vector<int>                   normalize_column_shares_vec(std::span<const int> raw);
    [[nodiscard]] std::optional<std::array<int, 10>> parse_column_shares_v2(std::string_view encoded) noexcept;
    [[nodiscard]] std::string                        format_column_shares_v2(const std::array<int, 10>& shares);

    [[nodiscard]] std::string         format_recent_library_label(const std::filesystem::path& path);
}
