#include "pch.hpp"

#include "ui/Icons.hpp"

namespace ui
{
    namespace
    {
        std::string_view icon_svg_body(const icon_id id) noexcept
        {
            switch (id)
            {
            case icon_id::open_library:
                return R"(<path d="M2 4.5A1.5 1.5 0 0 1 3.5 3H6.2L7.7 4.5H12.5A1.5 1.5 0 0 1 14 6V12A1.5 1.5 0 0 1 12.5 13.5H3.5A1.5 1.5 0 0 1 2 12V4.5Z" fill="none" stroke="COLOR" stroke-width="1.4" stroke-linejoin="round"/>)";

            case icon_id::save_book:
                return R"(<path d="M8 2.2V9.8M8 9.8L5.2 7M8 9.8L10.8 7M2.8 11.2V12.5A1 1 0 0 0 3.8 13.5H12.2A1 1 0 0 0 13.2 12.5V11.2" fill="none" stroke="COLOR" stroke-width="1.45" stroke-linecap="round" stroke-linejoin="round"/>)";

            case icon_id::open_book:
                return R"(<path d="M2.2 4A1.5 1.5 0 0 1 3.7 2.8H6.5A1.8 1.8 0 0 1 8 3.9A1.8 1.8 0 0 1 9.5 2.8H12.3A1.5 1.5 0 0 1 13.8 4V12.2A1 1 0 0 1 12.8 13.2H9.3A1.5 1.5 0 0 0 8 14A1.5 1.5 0 0 0 6.7 13.2H3.2A1 1 0 0 1 2.2 12.2V4ZM8 3.9V13.6" fill="none" stroke="COLOR" stroke-width="1.35" stroke-linejoin="round"/>)";

            case icon_id::open_folder:
                return R"(<path d="M2 4.5A1.3 1.3 0 0 1 3.3 3.2H6L7.4 4.6H12.2A1.3 1.3 0 0 1 13.5 5.9V7M2.3 12.8L3.7 7.2H14.2L12.8 12.8H2.3Z" fill="none" stroke="COLOR" stroke-width="1.35" stroke-linecap="round" stroke-linejoin="round"/>)";

            case icon_id::settings:
                return R"(<circle cx="8" cy="8" r="2.3" fill="none" stroke="COLOR" stroke-width="1.4"/><path d="M8 1.8V3.5M8 12.5V14.2M1.8 8H3.5M12.5 8H14.2M3.6 3.6L4.8 4.8M11.2 11.2L12.4 12.4M12.4 3.6L11.2 4.8M4.8 11.2L3.6 12.4" fill="none" stroke="COLOR" stroke-width="1.45" stroke-linecap="round"/><circle cx="8" cy="8" r="4.6" fill="none" stroke="COLOR" stroke-width="1.15" stroke-dasharray="1.8 1.8"/>)";

            case icon_id::history_back:
                return R"(<path d="M10.2 3.2L5.4 8L10.2 12.8" fill="none" stroke="COLOR" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round"/>)";

            case icon_id::history_forward:
                return R"(<path d="M5.8 3.2L10.6 8L5.8 12.8" fill="none" stroke="COLOR" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round"/>)";

            case icon_id::search:
                return R"(<circle cx="7" cy="7" r="4.4" fill="none" stroke="COLOR" stroke-width="1.55"/><path d="M10.4 10.4L13.8 13.8" fill="none" stroke="COLOR" stroke-width="1.6" stroke-linecap="round"/>)";

            case icon_id::clear:
                return R"(<circle cx="8" cy="8" r="5.8" fill="COLOR" fill-opacity="0.22"/><path d="M5.6 5.6L10.4 10.4M10.4 5.6L5.6 10.4" fill="none" stroke="COLOR" stroke-width="1.5" stroke-linecap="round"/>)";

            case icon_id::help:
                return R"(<circle cx="8" cy="8" r="6" fill="none" stroke="COLOR" stroke-width="1.3"/><path d="M6.3 6.2A1.8 1.8 0 0 1 9.8 6.8C9.8 7.9 8.1 8.2 8.1 9.4" fill="none" stroke="COLOR" stroke-width="1.35" stroke-linecap="round"/><circle cx="8.1" cy="11.6" r="0.8" fill="COLOR"/>)";

            case icon_id::dropdown:
                return R"(<path d="M4.5 6.2L8 10L11.5 6.2" fill="none" stroke="COLOR" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"/>)";

            case icon_id::sidebar:
                return R"(<rect x="2" y="2.8" width="12" height="10.4" rx="1.6" fill="none" stroke="COLOR" stroke-width="1.35"/><line x1="6" y1="2.8" x2="6" y2="13.2" stroke="COLOR" stroke-width="1.35"/>)";
            }

            return {};
        }
    }

    wxBitmapBundle make_svg_icon(const icon_id id, const wxColour& colour, const int logical_size)
    {
        const std::string hex = std::format("#{:02x}{:02x}{:02x}", colour.Red(), colour.Green(), colour.Blue());
        std::string       svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 16 16\">";
        svg.append(icon_svg_body(id));
        svg.append("</svg>");

        size_t pos = 0;
        while ((pos = svg.find("COLOR", pos)) != std::string::npos)
        {
            svg.replace(pos, 5, hex);
            pos += hex.size();
        }

        return wxBitmapBundle::FromSVG(svg.c_str(), wxSize(logical_size, logical_size));
    }
}
