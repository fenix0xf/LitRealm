#pragma once

#include "pch.hpp"

#include "gen/LitRealmFrames.h"

class wxStaticBitmap;

namespace ui
{
    class BookListCtrl;

    class MainFrame : public gen::MainFrameBase
    {
    public:
        MainFrame();

    private:
        void on_open_library(wxCommandEvent& event);
        void on_settings(wxCommandEvent& event);
        void on_save_book(wxCommandEvent& event);
        void on_show_deleted(wxCommandEvent& event);
        void on_about(wxCommandEvent& event);
        void on_exit(wxCommandEvent& event);

        void set_placeholder();

        BookListCtrl*   m_list{};
        wxStaticBitmap* m_cover{};
        bool            m_show_deleted{};
    };
}
