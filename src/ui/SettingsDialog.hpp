#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_export.hpp"
#include "gen/LitRealmFrames.h"

namespace ui
{
    struct settings_values
    {
        wxString                inpx_path;
        wxString                output_dir;
        wxString                language;
        wxString                filename_template;
        litrealm::export_format export_format{litrealm::export_format::original};
        bool                    show_deleted{};
    };

    class SettingsDialog : public gen::SettingsDialogBase
    {
    public:
        SettingsDialog(wxWindow*                  parent,
                       const settings_values&     current,
                       const litrealm::book_item* sample,
                       const std::filesystem::path& i18n_dir);

        [[nodiscard]] const settings_values& values() const;

    private:
        void                    on_ok(wxCommandEvent& event);
        void                    on_template_changed(wxCommandEvent& event);
        void                    update_preview();
        litrealm::export_format selected_format() const;

        settings_values            m_values;
        litrealm::book_item        m_sample_storage;
        const litrealm::book_item* m_sample{};
        std::vector<std::string>   m_languages;
        wxChoice*                  m_formatChoice{};
    };
}
