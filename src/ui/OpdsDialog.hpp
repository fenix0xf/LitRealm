#pragma once

#include "pch.hpp"

#include "opds/opds_server.hpp"

#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dialog.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/timer.h>

#include <functional>
#include <vector>

namespace ui
{
    struct opds_ui_settings
    {
        litrealm::opds::opds_config config;
        bool                        auto_start{};
    };

    [[nodiscard]] opds_ui_settings load_opds_settings();
    void                           save_opds_settings(const opds_ui_settings& settings);

    class OpdsDialog : public wxDialog
    {
    public:
        OpdsDialog(wxWindow*                                                     parent,
                   litrealm::opds::opds_server&                                  server,
                   std::function<std::expected<uint16_t, std::string>(const opds_ui_settings&)> on_start,
                   std::function<void()>                                         on_stop);
        ~OpdsDialog() override;

    private:
        class QrCanvas;

        opds_ui_settings collect_settings() const;
        void             refresh_ui();
        void             update_url_and_qr();
        void             on_toggle_server(wxCommandEvent& event);
        void             on_copy_url(wxCommandEvent& event);
        void             on_stats_timer(wxTimerEvent& event);

        litrealm::opds::opds_server&                                                 m_server;
        std::function<std::expected<uint16_t, std::string>(const opds_ui_settings&)> m_on_start;
        std::function<void()>                                                        m_on_stop;

        wxStaticText*               m_statusText{};
        wxButton*                   m_toggleBtn{};
        wxChoice*                   m_bindChoice{};
        wxSpinCtrl*                 m_portSpin{};
        wxTextCtrl*                 m_userText{};
        wxTextCtrl*                 m_passText{};
        wxCheckBox*                 m_autoStartCheck{};
        std::vector<wxCheckBox*>    m_formatChecks;
        wxChoice*                   m_ipChoice{};
        wxTextCtrl*                 m_urlText{};
        wxButton*                   m_copyBtn{};
        QrCanvas*                   m_qrCanvas{};
        wxStaticText*               m_firewallHint{};
        wxStaticText*               m_statsText{};
        wxTimer                     m_timer;
        std::vector<std::string>    m_lan_ips;
    };
}
