#include "pch.hpp"
#include "assets.hpp"

namespace ui::assets
{
    constexpr uint8_t g_app_image[] = {

#embed "LitRealm.png"

    };

    wxImage& AppImage()
    {
        static wxImage image = []()
        {
            wxMemoryInputStream stream(g_app_image, sizeof(g_app_image));
            return wxImage(stream, wxBITMAP_TYPE_PNG);
        }();

        return image;
    }

    wxIcon& AppIcon()
    {
        static wxIcon icon = []()
        {
            wxIcon icon;
            icon.CopyFromBitmap(AppImage());
            return icon;
        }();

        return icon;
    }
}
