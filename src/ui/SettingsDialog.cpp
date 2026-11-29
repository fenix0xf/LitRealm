#include "pch.hpp"

#include "ui/SettingsDialog.hpp"

#include "ui/Format.hpp"
#include "ui/I18n.hpp"

#include "books_export.hpp"

#include <wx/intl.h>

namespace ui
{
    namespace
    {
        std::filesystem::path to_fs_path(const wxString& text)
        {
#ifdef _WIN32
            return std::filesystem::path{text.ToStdWstring()};
#else
            return std::filesystem::path{text.ToStdString(wxConvUTF8)};
#endif
        }

        wxString language_label(const std::string& code)
        {
            const wxString code_string = wxString::FromAscii(code.c_str());

            if (const auto* info = wxLocale::FindLanguageInfo(code_string); info)
            {
                return info->Description + " (" + code_string + ")";
            }

            return code_string;
        }
    }

    SettingsDialog::SettingsDialog(wxWindow*                    parent,
                                   const settings_values&       current,
                                   const litrealm::book_item*   sample,
                                   const std::filesystem::path& i18n_dir) :
        SettingsDialogBase{parent},
        m_values{current},
        m_sample{sample}
    {
        m_sample_storage.unique_id = 12345;
        m_sample_storage.authors.emplace_back("Стругацкий,Аркадий,Натанович", ',');
        m_sample_storage.title                   = "Понедельник начинается в субботу";
        m_sample_storage.series.name             = "Миры братьев Стругацких";
        m_sample_storage.series.num_in_series    = 1;
        m_sample_storage.genres.emplace_back("sf");
        m_sample_storage.file.name               = "12345";
        m_sample_storage.file.ext                = "fb2";
        m_sample_storage.file.size               = 250000;
        m_sample_storage.date                    = litrealm::book_date{"1972-01-01"};
        m_sample_storage.lang                    = "ru";

        if (!m_sample)
        {
            m_sample = &m_sample_storage;
        }

        // A library on a detached drive is still the configured one, so its path is shown as is.
        if (!current.inpx_path.empty())
        {
            m_inpxPicker->SetPath(current.inpx_path);
        }

        if (!current.output_dir.empty() && std::filesystem::is_directory(to_fs_path(current.output_dir)))
        {
            m_outputPicker->SetPath(current.output_dir);
        }

        m_limitSpin->SetRange(100, 1000000);
        m_limitSpin->SetValue(static_cast<int>(std::clamp<long>(current.result_limit, 100, 1000000)));
        m_showDeletedCheck->SetValue(current.show_deleted);

        const wxString template_value =
            current.filename_template.empty() ? from_utf8(litrealm::default_filename_template) : current.filename_template;
        m_templateText->SetValue(template_value);

        for (const auto& variable : litrealm::filename_variables())
        {
            m_variablesList->Append(from_utf8(variable.name) + "  -  " + from_utf8(variable.description));
        }

        m_languageChoice->Append(_("System default"));
        m_languages.emplace_back();

        for (const auto& code : available_translations(i18n_dir))
        {
            m_languageChoice->Append(language_label(code));
            m_languages.push_back(code);
        }

        int selection = 0;

        for (size_t i = 1; i < m_languages.size(); ++i)
        {
            if (m_languages[i] == current.language.ToStdString(wxConvUTF8))
            {
                selection = static_cast<int>(i);
                break;
            }
        }

        m_languageChoice->SetSelection(selection);

        m_templateText->Bind(wxEVT_TEXT, &SettingsDialog::on_template_changed, this);
        m_okButton->Bind(wxEVT_BUTTON, &SettingsDialog::on_ok, this);
        m_cancelButton->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CANCEL); });
        m_okButton->SetDefault();
        SetEscapeId(wxID_CANCEL);

        update_preview();
    }

    const settings_values& SettingsDialog::values() const
    {
        return m_values;
    }

    void SettingsDialog::on_template_changed(wxCommandEvent&)
    {
        update_preview();
    }

    void SettingsDialog::update_preview()
    {
        wxString template_value = m_templateText->GetValue();

        if (template_value.empty())
        {
            template_value = from_utf8(litrealm::default_filename_template);
        }

        const auto filename = litrealm::make_export_filename(*m_sample, template_value.ToStdString(wxConvUTF8));

        wxString preview = _("Preview:");

        if (filename)
        {
            preview += " " + from_utf8(*filename);
        }
        else
        {
            preview += " " + from_utf8(filename.error());
        }

        m_previewLabel->SetLabel(preview);
        m_previewLabel->Wrap(-1);
        Layout();
    }

    void SettingsDialog::on_ok(wxCommandEvent&)
    {
        const wxString inpx_path = m_inpxPicker->GetPath();

        // An empty path explicitly clears the library. An unchanged path is kept even when the file is
        // unreachable: the library may sit on a detached drive, and the other settings are still worth
        // saving. Only a newly typed path is checked.
        if (!inpx_path.empty() && inpx_path != m_values.inpx_path && !std::filesystem::is_regular_file(to_fs_path(inpx_path)))
        {
            wxMessageBox(_("The selected INPX file does not exist."), _("Settings"), wxOK | wxICON_ERROR, this);
            return;
        }

        const wxString output_dir = m_outputPicker->GetPath();

        if (!output_dir.empty() && !std::filesystem::is_directory(to_fs_path(output_dir)))
        {
            wxMessageBox(_("The selected output folder does not exist."), _("Settings"), wxOK | wxICON_ERROR, this);
            return;
        }

        wxString filename_template = m_templateText->GetValue();

        if (filename_template.empty())
        {
            filename_template = from_utf8(litrealm::default_filename_template);
        }

        if (const auto valid = litrealm::validate_filename_template(filename_template.ToStdString(wxConvUTF8)); !valid)
        {
            wxMessageBox(from_utf8(valid.error()), _("Settings"), wxOK | wxICON_ERROR, this);
            return;
        }

        if (const auto filename = litrealm::make_export_filename(*m_sample, filename_template.ToStdString(wxConvUTF8)); !filename)
        {
            wxMessageBox(from_utf8(filename.error()), _("Settings"), wxOK | wxICON_ERROR, this);
            return;
        }

        m_values.inpx_path         = inpx_path;
        m_values.output_dir        = output_dir;
        m_values.language          = wxString::FromAscii(m_languages[static_cast<size_t>(std::max(0, m_languageChoice->GetSelection()))].c_str());
        m_values.filename_template = filename_template;
        m_values.result_limit      = std::clamp<long>(m_limitSpin->GetValue(), 100, 1000000);
        m_values.show_deleted      = m_showDeletedCheck->GetValue();

        EndModal(wxID_OK);
    }
}
