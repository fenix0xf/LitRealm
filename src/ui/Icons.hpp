#pragma once

#include "pch.hpp"

#include <wx/bmpbndl.h>

namespace ui
{
    enum class icon_id
    {
        open_library,
        save_book,
        open_book,
        open_folder,
        settings,
        history_back,
        history_forward,
        search,
        clear,
        help,
        dropdown,
        sidebar,
    };

    // Builds a HiDPI-sharp vector icon tinted to `colour` at `logical_size` DIPs.
    [[nodiscard]] wxBitmapBundle make_svg_icon(icon_id id, const wxColour& colour, int logical_size = 16);
}
