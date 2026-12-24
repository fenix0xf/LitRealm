#include "pch.hpp"

#include "ui/OpdsDialog.hpp"

#include "opds/qr_code.hpp"
#include "opds/socket_platform.hpp"
#include "ui/Format.hpp"

#include <wx/button.h>
#include <wx/clipbrd.h>
#include <wx/config.h>
#include <wx/dcbuffer.h>
#include <wx/msgdlg.h>
#include <wx/settings.h>

#include <algorithm>
#include <format>

namespace ui
{
    opds_ui_settings load_opds_settings()
    {
        opds_ui_settings s;
        wxConfigBase*    cfg = wxConfigBase::Get();
        if (!cfg)
        {
            return s;
        }

        wxString bind_host;
        cfg->Read("opds/bind_host", &bind_host, "0.0.0.0");
        s.config.bind_host = bind_host.ToStdString(wxConvUTF8);
        if (s.config.bind_host != "127.0.0.1")
        {
            s.config.bind_host = "0.0.0.0";
        }

        long port = 8085;
        cfg->Read("opds/port", &port, 8085);
        s.config.port = static_cast<uint16_t>(std::clamp<long>(port, 1024, 65535));

        wxString user;
        wxString pass;
        cfg->Read("opds/username", &user, "");
        cfg->Read("opds/password", &pass, "");
        s.config.username = user.ToStdString(wxConvUTF8);
        s.config.password = pass.ToStdString(wxConvUTF8);

        cfg->Read("opds/auto_start", &s.auto_start, false);

        wxString fmts;
        if (cfg->Read("opds/formats", &fmts) && !fmts.empty())
        {
            s.config.offered_formats.clear();
            const std::string raw = fmts.ToStdString(wxConvUTF8);
            size_t            pos = 0;
            while (pos < raw.size())
            {
                const size_t next = raw.find(',', pos);
                const auto   part = std::string_view{raw}.substr(pos, next == std::string::npos ? raw.size() - pos : next - pos);
                if (!part.empty())
                {
                    const auto f = litrealm::parse_export_format(part);
                    if (std::ranges::find(s.config.offered_formats, f) == s.config.offered_formats.end())
                    {
                        s.config.offered_formats.push_back(f);
                    }
                }
                if (next == std::string::npos) break;
                pos = next + 1;
            }
        }
        if (s.config.offered_formats.empty())
        {
            s.config.offered_formats = {
                litrealm::export_format::epub3,
                litrealm::export_format::fb2_zip,
                litrealm::export_format::original,
            };
        }
        return s;
    }

    void save_opds_settings(const opds_ui_settings& s)
    {
        wxConfigBase* cfg = wxConfigBase::Get();
        if (!cfg) return;

        cfg->Write("opds/bind_host", from_utf8(s.config.bind_host));
        cfg->Write("opds/port", static_cast<long>(s.config.port));
        cfg->Write("opds/username", from_utf8(s.config.username));
        cfg->Write("opds/password", from_utf8(s.config.password));
        cfg->Write("opds/auto_start", s.auto_start);

        std::string fmts;
        for (size_t i = 0; i < s.config.offered_formats.size(); ++i)
        {
            if (i > 0) fmts.push_back(',');
            fmts.append(litrealm::export_format_key(s.config.offered_formats[i]));
        }
        cfg->Write("opds/formats", from_utf8(fmts));
        cfg->Flush();
    }

    class OpdsDialog::QrCanvas : public wxPanel
    {
    public:
        explicit QrCanvas(wxWindow* parent) :
            wxPanel(parent, wxID_ANY, wxDefaultPosition, parent->FromDIP(wxSize(180, 180)), wxBORDER_SIMPLE)
        {
            SetMinSize(FromDIP(wxSize(180, 180)));
            SetBackgroundStyle(wxBG_STYLE_PAINT);
            Bind(wxEVT_PAINT, &QrCanvas::on_paint, this);
        }

        void set_url(const std::string_view url)
        {
            m_qr = std::nullopt;
            if (!url.empty())
            {
                if (auto encoded = litrealm::opds::encode_qr_v1_v4_l(url))
                {
                    m_qr = std::move(*encoded);
                }
            }
            Refresh(false);
        }

    private:
        void on_paint(wxPaintEvent&)
        {
            wxAutoBufferedPaintDC dc{this};
            const wxSize          sz = GetClientSize();
            dc.SetBrush(*wxWHITE_BRUSH);
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.DrawRectangle(0, 0, sz.x, sz.y);

            if (!m_qr)
            {
                dc.SetTextForeground(*wxBLACK);
                const wxString msg = _("No QR");
                const wxSize   ts  = dc.GetTextExtent(msg);
                dc.DrawText(msg, (sz.x - ts.x) / 2, (sz.y - ts.y) / 2);
                return;
            }

            constexpr int quiet = 4;
            const int     total = m_qr->size + quiet * 2;
            const int     side  = std::min(sz.x, sz.y);
            const int     scale = std::max(1, side / total);
            const int     draw  = scale * total;
            const int     ox    = (sz.x - draw) / 2;
            const int     oy    = (sz.y - draw) / 2;

            dc.SetBrush(*wxBLACK_BRUSH);
            for (int y = 0; y < m_qr->size; ++y)
            {
                for (int x = 0; x < m_qr->size; ++x)
                {
                    if (m_qr->at(x, y))
                    {
                        dc.DrawRectangle(ox + (x + quiet) * scale, oy + (y + quiet) * scale, scale, scale);
                    }
                }
            }
        }

        std::optional<litrealm::opds::qr_matrix> m_qr;
    };

    OpdsDialog::OpdsDialog(wxWindow*                                                                    parent,
                           litrealm::opds::opds_server&                                                 server,
                           std::function<std::expected<uint16_t, std::string>(const opds_ui_settings&)> on_start,
                           std::function<void()>                                                        on_stop) :
        wxDialog(parent,
                 wxID_ANY,
                 _("OPDS Server (LAN)"),
                 wxDefaultPosition,
                 wxDefaultSize,
                 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
        m_server{server},
        m_on_start{std::move(on_start)},
        m_on_stop{std::move(on_stop)},
        m_timer{this}
    {
        const auto saved = load_opds_settings();
        m_lan_ips        = litrealm::opds::enumerate_lan_ipv4();

        auto* root = new wxBoxSizer(wxVERTICAL);

        // Status + Start/Stop bar.
        auto* status_row = new wxBoxSizer(wxHORIZONTAL);
        m_statusText     = new wxStaticText(this, wxID_ANY, _("Stopped"));
        wxFont bf        = m_statusText->GetFont();
        bf.MakeBold();
        m_statusText->SetFont(bf);
        m_toggleBtn = new wxButton(this, wxID_ANY, _("Start server"));
        status_row->Add(m_statusText, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
        status_row->Add(m_toggleBtn, 0, wxALIGN_CENTER_VERTICAL);
        root->Add(status_row, 0, wxEXPAND | wxALL, FromDIP(12));

        // Middle two-column area: settings left, QR + URL right.
        auto* mid  = new wxBoxSizer(wxHORIZONTAL);
        auto* left = new wxBoxSizer(wxVERTICAL);

        auto* grid = new wxFlexGridSizer(2, FromDIP(6), FromDIP(8));
        grid->AddGrowableCol(1, 1);

        grid->Add(new wxStaticText(this, wxID_ANY, _("Bind address:")), 0, wxALIGN_CENTER_VERTICAL);
        wxArrayString bind_opts;
        bind_opts.Add(_("LAN (0.0.0.0)"));
        bind_opts.Add(_("Localhost only (127.0.0.1)"));
        m_bindChoice = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, bind_opts);
        m_bindChoice->SetSelection(saved.config.bind_host == "127.0.0.1" ? 1 : 0);
        grid->Add(m_bindChoice, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, _("Port:")), 0, wxALIGN_CENTER_VERTICAL);
        m_portSpin = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, 1024, 65535, saved.config.port);
        grid->Add(m_portSpin, 0);

        grid->Add(new wxStaticText(this, wxID_ANY, _("Username (optional):")), 0, wxALIGN_CENTER_VERTICAL);
        m_userText = new wxTextCtrl(this, wxID_ANY, from_utf8(saved.config.username));
        grid->Add(m_userText, 1, wxEXPAND);

        grid->Add(new wxStaticText(this, wxID_ANY, _("Password (optional):")), 0, wxALIGN_CENTER_VERTICAL);
        m_passText = new wxTextCtrl(this, wxID_ANY, from_utf8(saved.config.password), wxDefaultPosition, wxDefaultSize, wxTE_PASSWORD);
        grid->Add(m_passText, 1, wxEXPAND);

        left->Add(grid, 0, wxEXPAND | wxBOTTOM, FromDIP(8));

        m_autoStartCheck = new wxCheckBox(this, wxID_ANY, _("Start OPDS server automatically at launch"));
        m_autoStartCheck->SetValue(saved.auto_start);
        left->Add(m_autoStartCheck, 0, wxBOTTOM, FromDIP(8));

        left->Add(new wxStaticText(this, wxID_ANY, _("Download formats offered to e-readers:")), 0, wxBOTTOM, FromDIP(4));
        auto* fmt_grid = new wxFlexGridSizer(2, FromDIP(4), FromDIP(10));
        for (const auto& info : litrealm::export_formats())
        {
            auto* cb = new wxCheckBox(
                this,
                wxID_ANY,
                wxGetTranslation(wxString::FromUTF8(info.label.data(), info.label.size())));
            cb->SetValue(std::ranges::find(saved.config.offered_formats, info.format) != saved.config.offered_formats.end());
            m_formatChecks.push_back(cb);
            fmt_grid->Add(cb, 0);
        }
        left->Add(fmt_grid, 0, wxEXPAND);

        mid->Add(left, 1, wxEXPAND | wxRIGHT, FromDIP(14));

        // Right column: QR code, IP picker, URL + Copy.
        auto* right = new wxBoxSizer(wxVERTICAL);
        m_qrCanvas  = new QrCanvas(this);
        right->Add(m_qrCanvas, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, FromDIP(8));

        wxArrayString ip_choices;
        for (const auto& ip : m_lan_ips)
        {
            ip_choices.Add(from_utf8(ip));
        }
        m_ipChoice = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, ip_choices);
        if (!ip_choices.IsEmpty()) m_ipChoice->SetSelection(0);
        right->Add(m_ipChoice, 0, wxEXPAND | wxBOTTOM, FromDIP(4));

        auto* url_row = new wxBoxSizer(wxHORIZONTAL);
        m_urlText     = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
        m_copyBtn     = new wxButton(this, wxID_ANY, _("Copy"));
        url_row->Add(m_urlText, 1, wxEXPAND | wxRIGHT, FromDIP(4));
        url_row->Add(m_copyBtn, 0);
        right->Add(url_row, 0, wxEXPAND | wxBOTTOM, FromDIP(6));

        m_firewallHint = new wxStaticText(this, wxID_ANY, wxEmptyString);
        wxFont sf      = m_firewallHint->GetFont();
        sf.MakeSmaller();
        m_firewallHint->SetFont(sf);
        m_firewallHint->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
        m_firewallHint->Wrap(FromDIP(210));
        right->Add(m_firewallHint, 0, wxEXPAND);

        mid->Add(right, 0, wxEXPAND);
        root->Add(mid, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(12));

        // Live stats + Close button.
        m_statsText = new wxStaticText(this, wxID_ANY, wxEmptyString);
        m_statsText->SetFont(sf);
        m_statsText->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
        root->Add(m_statsText, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));

        auto* btn_row = new wxBoxSizer(wxHORIZONTAL);
        auto* close   = new wxButton(this, wxID_OK, _("Close"));
        close->SetDefault();
        btn_row->AddStretchSpacer(1);
        btn_row->Add(close, 0);
        root->Add(btn_row, 0, wxEXPAND | wxALL, FromDIP(12));

        m_toggleBtn->Bind(wxEVT_BUTTON, &OpdsDialog::on_toggle_server, this);
        m_copyBtn->Bind(wxEVT_BUTTON, &OpdsDialog::on_copy_url, this);
        m_bindChoice->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { update_url_and_qr(); });
        m_ipChoice->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { update_url_and_qr(); });
        m_portSpin->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) { update_url_and_qr(); });
        Bind(wxEVT_TIMER, &OpdsDialog::on_stats_timer, this);

        refresh_ui();
        SetSizerAndFit(root);
        SetEscapeId(wxID_OK);
        CentreOnParent();
        m_timer.Start(1000);
    }

    OpdsDialog::~OpdsDialog()
    {
        m_timer.Stop();
        save_opds_settings(collect_settings());
    }

    opds_ui_settings OpdsDialog::collect_settings() const
    {
        opds_ui_settings s;
        s.config.bind_host = (m_bindChoice->GetSelection() == 1) ? "127.0.0.1" : "0.0.0.0";
        s.config.port      = static_cast<uint16_t>(std::clamp(m_portSpin->GetValue(), 1024, 65535));
        s.config.username  = m_userText->GetValue().ToStdString(wxConvUTF8);
        s.config.password  = m_passText->GetValue().ToStdString(wxConvUTF8);
        s.auto_start       = m_autoStartCheck->GetValue();

        s.config.offered_formats.clear();
        const auto all_fmts = litrealm::export_formats();
        for (size_t i = 0; i < m_formatChecks.size() && i < all_fmts.size(); ++i)
        {
            if (m_formatChecks[i]->GetValue())
            {
                s.config.offered_formats.push_back(all_fmts[i].format);
            }
        }
        if (s.config.offered_formats.empty())
        {
            s.config.offered_formats.push_back(litrealm::export_format::original);
        }
        return s;
    }

    void OpdsDialog::update_url_and_qr()
    {
        const bool     localhost = (m_bindChoice->GetSelection() == 1);
        const uint16_t port      = m_server.is_running()
                                       ? m_server.bound_port()
                                       : static_cast<uint16_t>(std::clamp(m_portSpin->GetValue(), 1024, 65535));

        std::string host = "127.0.0.1";
        if (!localhost)
        {
            const int sel = m_ipChoice->GetSelection();
            if (sel >= 0 && static_cast<size_t>(sel) < m_lan_ips.size())
            {
                host = m_lan_ips[static_cast<size_t>(sel)];
            }
        }
        m_ipChoice->Enable(!localhost);

        const std::string url = std::format("http://{}:{}/opds", host, port);
        m_urlText->ChangeValue(from_utf8(url));
        m_qrCanvas->set_url(url);
        m_firewallHint->SetLabel(
            localhost
                ? _("Listening on localhost only (127.0.0.1).")
                : wxString::Format(_("Allow inbound TCP port %u in your firewall for LAN e-readers."), port));
        m_firewallHint->Wrap(FromDIP(210));
        Layout();
    }

    void OpdsDialog::refresh_ui()
    {
        const auto st = m_server.stats();
        if (st.running)
        {
            m_statusText->SetLabel(wxString::Format(_("Running on port %u"), st.bound_port));
            m_toggleBtn->SetLabel(_("Stop server"));
        }
        else
        {
            m_statusText->SetLabel(_("Stopped"));
            m_toggleBtn->SetLabel(_("Start server"));
        }

        const bool editable = !st.running;
        m_bindChoice->Enable(editable);
        m_portSpin->Enable(editable);
        m_userText->Enable(editable);
        m_passText->Enable(editable);
        for (auto* cb : m_formatChecks)
        {
            cb->Enable(editable);
        }

        m_statsText->SetLabel(wxString::Format(_("Requests: %llu  |  Active downloads: %u  |  Cache hits: %llu"),
                                               static_cast<unsigned long long>(st.total_requests),
                                               st.active_downloads,
                                               static_cast<unsigned long long>(st.cache_hits)));
        update_url_and_qr();
    }

    void OpdsDialog::on_toggle_server(wxCommandEvent&)
    {
        if (m_server.is_running())
        {
            if (m_on_stop) m_on_stop();
        }
        else
        {
            const auto settings = collect_settings();
            save_opds_settings(settings);
            if (m_on_start)
            {
                const auto res = m_on_start(settings);
                if (!res)
                {
                    wxMessageBox(from_utf8(res.error()), _("OPDS Server"), wxOK | wxICON_ERROR, this);
                }
            }
        }
        refresh_ui();
    }

    void OpdsDialog::on_copy_url(wxCommandEvent&)
    {
        if (wxTheClipboard->Open())
        {
            wxTheClipboard->SetData(new wxTextDataObject{m_urlText->GetValue()});
            wxTheClipboard->Close();
        }
    }

    void OpdsDialog::on_stats_timer(wxTimerEvent&)
    {
        const auto st = m_server.stats();
        m_statsText->SetLabel(wxString::Format(_("Requests: %llu  |  Active downloads: %u  |  Cache hits: %llu"),
                                               static_cast<unsigned long long>(st.total_requests),
                                               st.active_downloads,
                                               static_cast<unsigned long long>(st.cache_hits)));
    }
}
