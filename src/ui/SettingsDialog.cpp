#include "pch.hpp"

#include "ui/SettingsDialog.hpp"

#include "ui/Format.hpp"
#include "ui/I18n.hpp"

#include "books_export.hpp"

#include <wx/statline.h>
#include <wx/wrapsizer.h>

#include <algorithm>

namespace ui
{
    SettingsDialog::SettingsDialog(wxWindow*                    parent,
                                   const settings_values&       current,
                                   const litrealm::book_item*   sample,
                                   const std::filesystem::path& i18n_dir) :
        wxDialog(parent,
                 wxID_ANY,
                 _("Settings"),
                 wxDefaultPosition,
                 wxDefaultSize,
                 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        m_values{current},
        m_sample{sample}
    {
        m_sample_storage.unique_id = 12345;
        m_sample_storage.authors.emplace_back("Стругацкий,Аркадий,Натанович", ',');
        m_sample_storage.title                = "Понедельник начинается в субботу";
        m_sample_storage.series.name          = "Миры братьев Стругацких";
        m_sample_storage.series.num_in_series = 1;
        m_sample_storage.genres.emplace_back("sf");
        m_sample_storage.file.name            = "12345";
        m_sample_storage.file.ext             = "fb2";
        m_sample_storage.file.size            = 250000;
        m_sample_storage.date                 = litrealm::book_date{"1972-01-01"};
        m_sample_storage.lang                 = "ru";

        if (!m_sample)
        {
            m_sample = &m_sample_storage;
        }

        const int margin = FromDIP(14);
        auto*     root   = new wxBoxSizer(wxVERTICAL);

        auto* grid = new wxFlexGridSizer(2, FromDIP(7), FromDIP(10));
        grid->AddGrowableCol(1, 1);

        // 1. Library (INPX) + Clear button.
        grid->Add(new wxStaticText(this, wxID_ANY, _("Library (INPX):")), 0, wxALIGN_CENTER_VERTICAL);
        {
            auto* row = new wxBoxSizer(wxHORIZONTAL);
            m_inpxPicker = new wxFilePickerCtrl(
                this,
                wxID_ANY,
                wxEmptyString,
                _("Select a file"),
                _("INPX files (*.inpx)|*.inpx|All files (*.*)|*.*"),
                wxDefaultPosition,
                wxDefaultSize,
                wxFLP_USE_TEXTCTRL | wxFLP_OPEN | wxFLP_FILE_MUST_EXIST);
            if (!current.inpx_path.empty())
            {
                m_inpxPicker->SetPath(current.inpx_path);
            }
            auto* clear_btn = new wxButton(this, wxID_ANY, _("Clear"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
            clear_btn->SetToolTip(_("Clear the configured library path"));
            clear_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
            {
                m_inpxPicker->SetPath(wxEmptyString);
                if (auto* ctrl = m_inpxPicker->GetTextCtrl())
                {
                    ctrl->ChangeValue(wxEmptyString);
                }
            });
            row->Add(m_inpxPicker, 1, wxEXPAND);
            row->AddSpacer(FromDIP(6));
            row->Add(clear_btn, 0, wxALIGN_CENTER_VERTICAL);
            grid->Add(row, 1, wxEXPAND);
        }

        // 2. Output folder.
        grid->Add(new wxStaticText(this, wxID_ANY, _("Output folder:")), 0, wxALIGN_CENTER_VERTICAL);
        m_outputPicker = new wxDirPickerCtrl(
            this,
            wxID_ANY,
            wxEmptyString,
            _("Select a folder"),
            wxDefaultPosition,
            wxDefaultSize,
            wxDIRP_USE_TEXTCTRL | wxDIRP_DIR_MUST_EXIST);
        if (!current.output_dir.empty())
        {
            m_outputPicker->SetPath(current.output_dir);
        }
        grid->Add(m_outputPicker, 1, wxEXPAND);

        const auto formats = litrealm::export_formats();
        auto populate_format_choice = [&](wxChoice* choice, const litrealm::export_format sel_fmt)
        {
            int sel = 0;
            for (size_t i = 0; i < formats.size(); ++i)
            {
                const auto& info = formats[i];
                choice->Append(wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
                if (info.format == sel_fmt)
                {
                    sel = static_cast<int>(i);
                }
            }
            choice->SetSelection(sel);
        };

        // 3. Export format.
        grid->Add(new wxStaticText(this, wxID_ANY, _("Export format:")), 0, wxALIGN_CENTER_VERTICAL);
        m_formatChoice = new wxChoice(this, wxID_ANY);
        populate_format_choice(m_formatChoice, current.export_format);
        grid->Add(m_formatChoice, 1, wxEXPAND);

        // 4. Existing file conflict policy.
        grid->Add(new wxStaticText(this, wxID_ANY, _("If file exists:")), 0, wxALIGN_CENTER_VERTICAL);
        m_conflictChoice = new wxChoice(this, wxID_ANY);
        m_conflictChoice->Append(_("Skip existing file"));
        m_conflictChoice->Append(_("Overwrite existing file"));
        m_conflictChoice->Append(_("Auto-rename (2)"));
        int conflict_sel = 0;
        if (current.conflict == litrealm::conflict_policy::overwrite)
        {
            conflict_sel = 1;
        }
        else if (current.conflict == litrealm::conflict_policy::auto_rename)
        {
            conflict_sel = 2;
        }
        m_conflictChoice->SetSelection(conflict_sel);
        grid->Add(m_conflictChoice, 1, wxEXPAND);

        // 5. Open book format.
        grid->Add(new wxStaticText(this, wxID_ANY, _("Open book format:")), 0, wxALIGN_CENTER_VERTICAL);
        m_openFormatChoice = new wxChoice(this, wxID_ANY);
        populate_format_choice(m_openFormatChoice, current.open_format);
        grid->Add(m_openFormatChoice, 1, wxEXPAND);

        // 6. External reader executable + Clear button.
        grid->Add(new wxStaticText(this, wxID_ANY, _("External reader:")), 0, wxALIGN_CENTER_VERTICAL);
        {
            auto* row = new wxBoxSizer(wxHORIZONTAL);
            m_readerPicker = new wxFilePickerCtrl(
                this,
                wxID_ANY,
                wxEmptyString,
                _("Select external reader"),
                _("All files (*.*)|*.*"),
                wxDefaultPosition,
                wxDefaultSize,
                wxFLP_USE_TEXTCTRL | wxFLP_OPEN);
            if (!current.reader_path.empty())
            {
                m_readerPicker->SetPath(current.reader_path);
            }
            auto* clear_btn = new wxButton(this, wxID_ANY, _("Clear"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
            clear_btn->SetToolTip(_("Use system default application"));
            clear_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
            {
                m_readerPicker->SetPath(wxEmptyString);
                if (auto* ctrl = m_readerPicker->GetTextCtrl())
                {
                    ctrl->ChangeValue(wxEmptyString);
                }
            });
            row->Add(m_readerPicker, 1, wxEXPAND);
            row->AddSpacer(FromDIP(6));
            row->Add(clear_btn, 0, wxALIGN_CENTER_VERTICAL);
            grid->Add(row, 1, wxEXPAND);
        }

        // 7. External reader arguments (optional; {file} replaced with book path).
        grid->Add(new wxStaticText(this, wxID_ANY, _("Reader arguments:")), 0, wxALIGN_CENTER_VERTICAL);
        m_readerArgsText = new wxTextCtrl(this, wxID_ANY, current.reader_args);
        m_readerArgsText->SetHint(_("Optional, e.g. --open {file}"));
        grid->Add(m_readerArgsText, 1, wxEXPAND);

        // 8. Theme.
        grid->Add(new wxStaticText(this, wxID_ANY, _("Theme:")), 0, wxALIGN_CENTER_VERTICAL);
        m_themeChoice = new wxChoice(this, wxID_ANY);
        m_themeChoice->Append(_("System default"));
        m_themeChoice->Append(_("Classic Light"));
        m_themeChoice->Append(_("Classic Dark"));
        int theme_sel = 0;
        if (current.theme == theme_mode::light)
        {
            theme_sel = 1;
        }
        else if (current.theme == theme_mode::dark)
        {
            theme_sel = 2;
        }
        m_themeChoice->SetSelection(theme_sel);
        grid->Add(m_themeChoice, 1, wxEXPAND);

        // 9. Language.
        grid->Add(new wxStaticText(this, wxID_ANY, _("Language:")), 0, wxALIGN_CENTER_VERTICAL);
        m_languageChoice = new wxChoice(this, wxID_ANY);
        m_languageChoice->Append(_("System default"));
        m_languages.emplace_back();

        for (const auto& entry : ui_languages(i18n_dir))
        {
            m_languageChoice->Append(entry.label);
            m_languages.push_back(entry.code);
        }

        int               lang_sel      = 0;
        const std::string current_lang  = current.language.ToStdString(wxConvUTF8);
        const std::string matched_canon = canonical_language_code(current_lang);
        for (size_t i = 1; i < m_languages.size(); ++i)
        {
            if (m_languages[i] == current_lang || m_languages[i] == matched_canon)
            {
                lang_sel = static_cast<int>(i);
                break;
            }
        }
        if (lang_sel == 0 && !current_lang.empty())
        {
            lang_sel = static_cast<int>(m_languages.size());
            m_languageChoice->Append(language_label(current_lang));
            m_languages.push_back(current_lang);
        }
        m_languageChoice->SetSelection(lang_sel);
        grid->Add(m_languageChoice, 1, wxEXPAND);

        // 10. Double-click action.
        grid->Add(new wxStaticText(this, wxID_ANY, _("Double-click book:")), 0, wxALIGN_CENTER_VERTICAL);
        m_doubleClickChoice = new wxChoice(this, wxID_ANY);
        m_doubleClickChoice->Append(_("Save book"));
        m_doubleClickChoice->Append(_("Open in reader"));
        m_doubleClickChoice->SetSelection(current.double_click == double_click_action::open ? 1 : 0);
        grid->Add(m_doubleClickChoice, 1, wxEXPAND);

        root->Add(grid, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, margin);
        root->AddSpacer(FromDIP(10));
        root->Add(new wxStaticLine(this), 0, wxEXPAND | wxLEFT | wxRIGHT, margin);
        root->AddSpacer(FromDIP(8));

        // Filename template section.
        root->Add(new wxStaticText(this, wxID_ANY, _("File name template (supports '/' subfolders and '[...]' optional blocks):")),
                  0, wxLEFT | wxRIGHT, margin);
        root->AddSpacer(FromDIP(4));
        {
            auto* tpl_row = new wxBoxSizer(wxHORIZONTAL);
            const wxString template_value =
                current.filename_template.empty() ? from_utf8(litrealm::default_filename_template) : current.filename_template;
            m_templateText = new wxTextCtrl(this, wxID_ANY, template_value);
            auto* reset_btn = new wxButton(this, wxID_ANY, _("Reset"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
            reset_btn->SetToolTip(_("Restore the default file name template"));
            reset_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
            {
                m_templateText->SetValue(from_utf8(litrealm::default_filename_template));
                m_templateText->SetFocus();
                m_templateText->SetInsertionPointEnd();
            });
            tpl_row->Add(m_templateText, 1, wxEXPAND);
            tpl_row->AddSpacer(FromDIP(6));
            tpl_row->Add(reset_btn, 0, wxALIGN_CENTER_VERTICAL);
            root->Add(tpl_row, 0, wxEXPAND | wxLEFT | wxRIGHT, margin);
        }
        root->AddSpacer(FromDIP(6));

        m_translitCheck = new wxCheckBox(this, wxID_ANY, _("Transliterate Cyrillic and accents to Latin"));
        m_translitCheck->SetValue(current.transliterate);
        root->Add(m_translitCheck, 0, wxLEFT | wxRIGHT, margin);
        root->AddSpacer(FromDIP(6));

        // Dynamic clickable variable chips populated directly from litrealm::filename_variables().
        root->Add(new wxStaticText(this, wxID_ANY, _("Insert variable:")), 0, wxLEFT | wxRIGHT, margin);
        root->AddSpacer(FromDIP(4));
        auto* chips_sizer = new wxWrapSizer(wxHORIZONTAL, wxREMOVE_LEADING_SPACES);
        m_raw_var_hint    = _("Click or focus a variable to insert it at the cursor.");
        for (const auto& variable : litrealm::filename_variables())
        {
            const wxString token = from_utf8(variable.name);
            const wxString desc  = wxGetTranslation(wxString::FromUTF8(variable.description.data(), variable.description.size()));
            auto*          btn   = new wxButton(this, wxID_ANY, token, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
            btn->SetToolTip(token + " — " + desc);
            btn->Bind(wxEVT_BUTTON, [this, token](wxCommandEvent&) { insert_variable(token); });
            btn->Bind(wxEVT_ENTER_WINDOW, [this, token, desc](wxMouseEvent& e)
            {
                set_var_hint(token + " — " + desc);
                e.Skip();
            });
            btn->Bind(wxEVT_SET_FOCUS, [this, token, desc](wxFocusEvent& e)
            {
                set_var_hint(token + " — " + desc);
                e.Skip();
            });
            chips_sizer->Add(btn, 0, wxRIGHT | wxBOTTOM, FromDIP(5));
        }
        root->Add(chips_sizer, 0, wxEXPAND | wxLEFT | wxRIGHT, margin);
        root->AddSpacer(FromDIP(4));

        m_varHintLabel = new wxStaticText(this, wxID_ANY, m_raw_var_hint);
        wxFont hint_font = m_varHintLabel->GetFont();
        hint_font.MakeSmaller();
        m_varHintLabel->SetFont(hint_font);
        m_varHintLabel->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
        root->Add(m_varHintLabel, 0, wxEXPAND | wxLEFT | wxRIGHT, margin);
        root->AddSpacer(FromDIP(6));

        m_previewLabel = new wxStaticText(this, wxID_ANY, _("Preview:"));
        root->Add(m_previewLabel, 0, wxEXPAND | wxLEFT | wxRIGHT, margin);
        root->AddSpacer(FromDIP(10));

        // Dialog buttons.
        auto* btn_row    = new wxBoxSizer(wxHORIZONTAL);
        auto* ok_btn     = new wxButton(this, wxID_OK, _("OK"));
        auto* cancel_btn = new wxButton(this, wxID_CANCEL, _("Cancel"));
        btn_row->AddStretchSpacer(1);
        btn_row->Add(ok_btn, 0, wxRIGHT, FromDIP(6));
        btn_row->Add(cancel_btn, 0);
        root->Add(btn_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, margin);

        SetSizer(root);

        auto save_caret = [this]
        {
            if (m_templateText)
            {
                m_templateText->GetSelection(&m_sel_from, &m_sel_to);
                m_has_caret = true;
            }
        };
        m_templateText->Bind(wxEVT_KILL_FOCUS, [save_caret](wxFocusEvent& e) { save_caret(); e.Skip(); });
        m_templateText->Bind(wxEVT_KEY_UP, [save_caret](wxKeyEvent& e) { save_caret(); e.Skip(); });
        m_templateText->Bind(wxEVT_LEFT_UP, [save_caret](wxMouseEvent& e) { save_caret(); e.Skip(); });

        m_formatChoice->Bind(wxEVT_CHOICE, &SettingsDialog::on_template_changed, this);
        m_translitCheck->Bind(wxEVT_CHECKBOX, &SettingsDialog::on_template_changed, this);
        m_templateText->Bind(wxEVT_TEXT, &SettingsDialog::on_template_changed, this);
        ok_btn->Bind(wxEVT_BUTTON, &SettingsDialog::on_ok, this);
        cancel_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CANCEL); });
        Bind(wxEVT_SIZE, [this](wxSizeEvent& e)
        {
            rewrap_labels();
            e.Skip();
        });

        ok_btn->SetDefault();
        SetEscapeId(wxID_CANCEL);

        const int target_w = FromDIP(660);
        SetClientSize(wxSize(target_w, FromDIP(560)));
        update_preview();
        Layout();
        const wxSize best    = GetSizer()->ComputeFittingClientSize(this);
        const int    final_w = std::max(target_w, std::min(best.x, FromDIP(760)));
        const int    final_h = std::max(best.y, FromDIP(500));
        SetMinSize(ClientToWindowSize(wxSize(FromDIP(540), final_h)));
        SetClientSize(wxSize(final_w, final_h));
        CentreOnParent();
    }

    const settings_values& SettingsDialog::values() const
    {
        return m_values;
    }

    void SettingsDialog::on_template_changed(wxCommandEvent&)
    {
        update_preview();
    }

    void SettingsDialog::insert_variable(const wxString& token)
    {
        if (!m_templateText)
        {
            return;
        }
        const long len  = m_templateText->GetLastPosition();
        long       from = m_has_caret ? std::clamp(m_sel_from, 0L, len) : len;
        long       to   = m_has_caret ? std::clamp(m_sel_to, from, len) : len;

        m_templateText->Replace(from, to, token);
        const long caret = from + static_cast<long>(token.length());
        m_templateText->SetFocus();
        m_templateText->SetInsertionPoint(caret);
        m_sel_from  = caret;
        m_sel_to    = caret;
        m_has_caret = true;
        update_preview();
    }

    litrealm::export_format SettingsDialog::selected_format(const wxChoice* choice) const
    {
        const auto formats = litrealm::export_formats();
        const int  sel     = choice ? choice->GetSelection() : 0;
        if (sel >= 0 && static_cast<size_t>(sel) < formats.size())
        {
            return formats[static_cast<size_t>(sel)].format;
        }
        return litrealm::export_format::original;
    }

    litrealm::conflict_policy SettingsDialog::selected_conflict() const
    {
        const int sel = m_conflictChoice ? m_conflictChoice->GetSelection() : 0;
        if (sel == 1) return litrealm::conflict_policy::overwrite;
        if (sel == 2) return litrealm::conflict_policy::auto_rename;
        return litrealm::conflict_policy::skip;
    }

    theme_mode SettingsDialog::selected_theme() const
    {
        const int sel = m_themeChoice ? m_themeChoice->GetSelection() : 0;
        if (sel == 1) return theme_mode::light;
        if (sel == 2) return theme_mode::dark;
        return theme_mode::system;
    }

    double_click_action SettingsDialog::selected_double_click() const
    {
        const int sel = m_doubleClickChoice ? m_doubleClickChoice->GetSelection() : 0;
        return sel == 1 ? double_click_action::open : double_click_action::save;
    }

    void SettingsDialog::update_preview()
    {
        wxString template_value = m_templateText->GetValue();

        if (template_value.empty())
        {
            template_value = from_utf8(litrealm::default_filename_template);
        }

        const auto format = selected_format(m_formatChoice);
        const auto& preview_book =
            litrealm::classify_export(*m_sample, format) == litrealm::export_compatibility::unsupported
                ? m_sample_storage
                : *m_sample;

        const std::string      tpl_utf8 = template_value.ToStdString(wxConvUTF8);
        litrealm::export_options opts;
        opts.filename_template = tpl_utf8;
        opts.format            = format;
        opts.transliterate     = m_translitCheck && m_translitCheck->GetValue();

        const auto filename = litrealm::make_export_filename(preview_book, opts);

        m_raw_preview = _("Preview:");
        if (filename)
        {
            m_raw_preview += " " + from_utf8(*filename);
        }
        else
        {
            m_raw_preview += " " + from_utf8(filename.error());
        }

        rewrap_labels();
    }

    void SettingsDialog::set_var_hint(const wxString& text)
    {
        m_raw_var_hint = text;
        rewrap_labels();
    }

    void SettingsDialog::rewrap_labels()
    {
        const int wrap_w = std::max(FromDIP(260), GetClientSize().x - FromDIP(28));
        if (m_varHintLabel)
        {
            m_varHintLabel->SetLabel(m_raw_var_hint);
            m_varHintLabel->Wrap(wrap_w);
        }
        if (m_previewLabel)
        {
            m_previewLabel->SetLabel(m_raw_preview);
            m_previewLabel->Wrap(wrap_w);
        }
        Layout();
    }

    void SettingsDialog::on_ok(wxCommandEvent&)
    {
        wxString inpx_path = m_inpxPicker->GetPath();
        if (auto* ctrl = m_inpxPicker->GetTextCtrl())
        {
            inpx_path = ctrl->GetValue();
            inpx_path.Trim(true);
            inpx_path.Trim(false);
        }

        std::error_code inpx_ec;
        if (!inpx_path.empty() && inpx_path != m_values.inpx_path
            && !std::filesystem::is_regular_file(to_fs_path(inpx_path), inpx_ec))
        {
            wxMessageBox(_("The selected INPX file does not exist."), _("Settings"), wxOK | wxICON_ERROR, this);
            return;
        }

        wxString output_dir = m_outputPicker->GetPath();
        if (auto* ctrl = m_outputPicker->GetTextCtrl())
        {
            output_dir = ctrl->GetValue();
            output_dir.Trim(true);
            output_dir.Trim(false);
        }

        std::error_code output_ec;
        if (!output_dir.empty() && output_dir != m_values.output_dir
            && !std::filesystem::is_directory(to_fs_path(output_dir), output_ec))
        {
            wxMessageBox(_("The selected output folder does not exist."), _("Settings"), wxOK | wxICON_ERROR, this);
            return;
        }

        wxString reader_path = m_readerPicker->GetPath();
        if (auto* ctrl = m_readerPicker->GetTextCtrl())
        {
            reader_path = ctrl->GetValue();
            reader_path.Trim(true);
            reader_path.Trim(false);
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

        m_values.inpx_path         = inpx_path;
        m_values.output_dir        = output_dir;
        const auto& selected_lang  = m_languages[static_cast<size_t>(std::max(0, m_languageChoice->GetSelection()))];
        m_values.language          = wxString::FromUTF8(selected_lang.data(), selected_lang.size());
        m_values.filename_template = filename_template;
        m_values.export_format     = selected_format(m_formatChoice);
        m_values.transliterate     = m_translitCheck && m_translitCheck->GetValue();
        m_values.conflict          = selected_conflict();
        m_values.open_format       = selected_format(m_openFormatChoice);
        m_values.reader_path       = reader_path;
        m_values.reader_args       = m_readerArgsText ? m_readerArgsText->GetValue() : wxString{};
        m_values.theme             = selected_theme();
        m_values.double_click      = selected_double_click();

        EndModal(wxID_OK);
    }
}
