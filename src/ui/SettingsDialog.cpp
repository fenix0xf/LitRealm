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

        if (!current.output_dir.empty())
        {
            m_outputPicker->SetPath(current.output_dir);
        }

        // Insert "Export format:" row dynamically right under "Output folder:" so generated
        // wxFormBuilder files stay untouched, and keep keyboard Tab order consistent.
        auto* format_sizer = new wxBoxSizer(wxHORIZONTAL);
        auto* format_label = new wxStaticText(this, wxID_ANY, _("Export format:"));
        format_sizer->Add(format_label, 0, wxALIGN_CENTER_VERTICAL | wxALL, 5);

        m_formatChoice = new wxChoice(this, wxID_ANY);
        int format_selection = 0;
        const auto formats   = litrealm::export_formats();
        for (size_t i = 0; i < formats.size(); ++i)
        {
            const auto& info = formats[i];
            m_formatChoice->Append(wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
            if (info.format == current.export_format)
            {
                format_selection = static_cast<int>(i);
            }
        }
        m_formatChoice->SetSelection(format_selection);
        m_formatChoice->MoveAfterInTabOrder(m_outputPicker);
        format_sizer->Add(m_formatChoice, 1, wxEXPAND | wxALL, 5);

        if (wxSizer* root_sizer = GetSizer())
        {
            root_sizer->Insert(2, format_sizer, 0, wxEXPAND | wxALL, 5);
        }

        m_showDeletedCheck->SetValue(current.show_deleted);

        const wxString template_value =
            current.filename_template.empty() ? from_utf8(litrealm::default_filename_template) : current.filename_template;
        m_templateText->SetValue(template_value);

        for (const auto& variable : litrealm::filename_variables())
        {
            m_variablesList->Append(from_utf8(variable.name) + "  -  " +
                                    wxGetTranslation(wxString::FromUTF8(variable.description.data(), variable.description.size())));
        }

        m_languageChoice->Append(_("System default"));
        m_languages.emplace_back();

        for (const auto& code : available_translations(i18n_dir))
        {
            m_languageChoice->Append(language_label(code));
            m_languages.push_back(code);
        }

        int               selection       = 0;
        const std::string current_lang    = current.language.ToStdString(wxConvUTF8);

        for (size_t i = 1; i < m_languages.size(); ++i)
        {
            if (m_languages[i] == current_lang)
            {
                selection = static_cast<int>(i);
                break;
            }
        }

        if (selection == 0 && !current_lang.empty())
        {
            // Keep a configured language even if its .mo catalog is temporarily missing.
            selection = static_cast<int>(m_languages.size());
            m_languageChoice->Append(language_label(current_lang));
            m_languages.push_back(current_lang);
        }

        m_languageChoice->SetSelection(selection);

        m_formatChoice->Bind(wxEVT_CHOICE, &SettingsDialog::on_template_changed, this);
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

    litrealm::export_format SettingsDialog::selected_format() const
    {
        const auto formats = litrealm::export_formats();
        const int  sel     = m_formatChoice ? m_formatChoice->GetSelection() : 0;
        if (sel >= 0 && static_cast<size_t>(sel) < formats.size())
        {
            return formats[static_cast<size_t>(sel)].format;
        }
        return litrealm::export_format::original;
    }

    void SettingsDialog::update_preview()
    {
        wxString template_value = m_templateText->GetValue();

        if (template_value.empty())
        {
            template_value = from_utf8(litrealm::default_filename_template);
        }

        const auto format = selected_format();
        // If the currently selected book in the main list is incompatible with `format` (e.g. a .pdf),
        // preview against the built-in FB2 sample so the chosen format's extension is still visible.
        const auto& preview_book =
            litrealm::classify_export(*m_sample, format) == litrealm::export_compatibility::unsupported
                ? m_sample_storage
                : *m_sample;

        const auto filename = litrealm::make_export_filename(preview_book, template_value.ToStdString(wxConvUTF8), format);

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
        std::error_code inpx_ec;

        if (!inpx_path.empty() && inpx_path != m_values.inpx_path
            && !std::filesystem::is_regular_file(to_fs_path(inpx_path), inpx_ec))
        {
            wxMessageBox(_("The selected INPX file does not exist."), _("Settings"), wxOK | wxICON_ERROR, this);
            return;
        }

        const wxString output_dir = m_outputPicker->GetPath();

        std::error_code output_ec;

        if (!output_dir.empty() && output_dir != m_values.output_dir
            && !std::filesystem::is_directory(to_fs_path(output_dir), output_ec))
        {
            wxMessageBox(_("The selected output folder does not exist."), _("Settings"), wxOK | wxICON_ERROR, this);
            return;
        }

        wxString filename_template = m_templateText->GetValue();

        if (filename_template.empty())
        {
            filename_template = from_utf8(litrealm::default_filename_template);
        }

        // Validate only the filename template so selecting a non-FB2 book in the main list
        // never blocks saving Settings for an FB2 target format.
        if (const auto valid = litrealm::validate_filename_template(filename_template.ToStdString(wxConvUTF8)); !valid)
        {
            wxMessageBox(from_utf8(valid.error()), _("Settings"), wxOK | wxICON_ERROR, this);
            return;
        }

        m_values.inpx_path         = inpx_path;
        m_values.output_dir        = output_dir;
        m_values.language          = wxString::FromAscii(m_languages[static_cast<size_t>(std::max(0, m_languageChoice->GetSelection()))].c_str());
        m_values.filename_template = filename_template;
        m_values.export_format     = selected_format();
        m_values.show_deleted      = m_showDeletedCheck->GetValue();

        EndModal(wxID_OK);
    }
}
