#pragma once

#include "pch.hpp"

#include "books_common.hpp"
#include "books_export.hpp"
#include "ui/Theme.hpp"

#include <wx/checkbox.h>
#include <wx/filepicker.h>

#include <filesystem>
#include <string>
#include <vector>

namespace ui
{
    struct settings_values
    {
        wxString                  inpx_path;
        wxString                  output_dir;
        wxString                  language;
        wxString                  filename_template;
        litrealm::export_format   export_format{litrealm::export_format::original};
        bool                      transliterate{};
        litrealm::conflict_policy conflict{litrealm::conflict_policy::skip};
        litrealm::export_format   open_format{litrealm::export_format::original};
        wxString                  reader_path;
        wxString                  reader_args;
        theme_mode                theme{theme_mode::system};
        double_click_action       double_click{double_click_action::save};
    };

    class SettingsDialog : public wxDialog
    {
    public:
        SettingsDialog(wxWindow*                    parent,
                       const settings_values&       current,
                       const litrealm::book_item*   sample,
                       const std::filesystem::path& i18n_dir);

        [[nodiscard]] const settings_values& values() const;

    private:
        void                      on_ok(wxCommandEvent& event);
        void                      on_template_changed(wxCommandEvent& event);
        void                      insert_variable(const wxString& token);
        void                      update_preview();
        void                      rewrap_labels();
        void                      set_var_hint(const wxString& text);
        litrealm::export_format   selected_format(const wxChoice* choice) const;
        litrealm::conflict_policy selected_conflict() const;
        theme_mode                selected_theme() const;
        double_click_action       selected_double_click() const;

        settings_values            m_values;
        litrealm::book_item        m_sample_storage;
        const litrealm::book_item* m_sample{};
        std::vector<std::string>   m_languages;

        wxFilePickerCtrl* m_inpxPicker{};
        wxDirPickerCtrl*  m_outputPicker{};
        wxChoice*         m_formatChoice{};
        wxChoice*         m_conflictChoice{};
        wxCheckBox*       m_translitCheck{};
        wxChoice*         m_openFormatChoice{};
        wxFilePickerCtrl* m_readerPicker{};
        wxTextCtrl*       m_readerArgsText{};
        wxChoice*         m_themeChoice{};
        wxChoice*         m_languageChoice{};
        wxChoice*         m_doubleClickChoice{};
        wxTextCtrl*       m_templateText{};
        wxStaticText*     m_varHintLabel{};
        wxStaticText*     m_previewLabel{};
        wxString          m_raw_var_hint;
        wxString          m_raw_preview;

        long m_sel_from{-1};
        long m_sel_to{-1};
        bool m_has_caret{};
    };
}
