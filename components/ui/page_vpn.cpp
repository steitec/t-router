#include <string.h>

#include "router.h"
#include "settings.h"
#include "tdeck.h"
#include "ui_kit.h"
#include "vpn.h"

using namespace Kit;

namespace {
lv_obj_t *state, *detail, *error, *login, *update, *fOn, *fLock, *fTrust;
uint32_t shownAt;
std::vector<std::string> files;
std::string chosen;

constexpr char kTerms[] = "https://www.cloudflare.com/application/terms/";

lv_obj_t *qrBeside(lv_obj_t *c, const char *content, int size) {
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_t *qr = lv_qrcode_create(c);
    lv_qrcode_set_size(qr, size);
    lv_obj_set_style_border_color(qr, kWhite, 0);
    lv_obj_set_style_border_width(qr, 6, 0);
    lv_qrcode_update(qr, content, strlen(content));
    lv_obj_t *col = lv_obj_create(c);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_height(col, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(col, 0, 0);
    lv_obj_set_style_pad_all(col, 2, 0);
    lv_obj_set_style_pad_row(col, 6, 0);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    return col;
}

std::string details(const vpn_status_t &v, const router_status_t &r) {
    switch (v.state) {
        case VPN_ON: return "This WiFi sees only encrypted data. Websites still recognize logins and cookies.";
        case VPN_TRUSTED: return std::string(r.ssid) + " is a trusted network.";
        case VPN_OFF: return "This WiFi can see which addresses your devices visit.";
        case VPN_LOGIN: return "This WiFi wants a login first.";
        case VPN_LOGIN_OPEN: return "Devices use this WiFi without VPN.";
        case VPN_UNREACHABLE: return "This WiFi seems to block the VPN. Trying again.";
        default: return r.blocked ? "Devices have no internet until the VPN is on." : "Devices use this WiFi without VPN.";
    }
}

void refresh(lv_timer_t *) {
    vpn_status_t v;
    router_status_t r;
    vpn_get_status(&v);
    router_get_status(&r);
    lv_color_t color;
    setText(state, Ui::vpnText(color));
    lv_obj_set_style_text_color(state, color, 0);
    setText(detail, details(v, r));
    setText(error, v.error);
    const bool show = v.state == VPN_LOGIN || v.state == VPN_LOGIN_OPEN;
    if (show == lv_obj_has_flag(login, LV_OBJ_FLAG_HIDDEN)) {
        if (show) lv_obj_remove_flag(login, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(login, LV_OBJ_FLAG_HIDDEN);
    }
    if (v.can_update && (v.state == VPN_UNREACHABLE || v.state == VPN_SETUP)) lv_obj_remove_flag(update, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(update, LV_OBJ_FLAG_HIDDEN);
}

void setOn(lv_event_t *) {
    const bool on = isOn(fOn);
    vpn_status_t v;
    vpn_get_status(&v);
    settings_t s;
    settings_get(&s);
    if (on && s.vpn_kind == VPN_KIND_WARP && !v.registered) {
        Ui::showVpnOffer();  // nothing goes to Cloudflare before the terms are accepted
        return;
    }
    s.vpn_on = on;
    settings_save(&s);
    vpn_apply();
}

void setLock(lv_event_t *) {
    if (!isOn(fLock)) {
        confirm("Allow internet without VPN?", "Whenever the VPN is not connected, this WiFi can see which addresses your "
                                               "devices visit. You get no warning on the devices.", "Allow", [] {
            settings_t s;
            settings_get(&s);
            s.vpn_lock = false;
            settings_save(&s);
            vpn_apply();
            Ui::showVpn();
        }, Ui::showVpn);
        return;
    }
    settings_t s;
    settings_get(&s);
    s.vpn_lock = true;
    settings_save(&s);
    vpn_apply();
}

void setTrust(lv_event_t *) {
    router_status_t r;
    router_get_status(&r);
    settings_set_trusted(r.ssid, isOn(fTrust));
    router_apply_vpn();
}

void importFile() {
    std::string content;
    vpn_profile_t p;
    const char *err = SdCard::read(chosen, content, 8192) ? vp_parse_conf(content.c_str(), &p) : "The file cannot be read";
    if (!err && vpn_use_file(&p) != ESP_OK) err = "The access data could not be stored";
    content.assign(content.size(), 0);
    memset(&p, 0, sizeof(p));
    if (err) message("WireGuard file", err, Ui::showVpnFiles);
    else message("WireGuard file", "The VPN is switched on with this file. t-router does not need the file any more. Delete "
                                   "it from the card if others can get at it.", Ui::showVpn);
}

void loginOpen() {
    lv_obj_t *f;
    lv_obj_t *c = screen("WiFi login", Ui::showVpn, &f);
    lv_obj_t *col = qrBeside(c, "http://neverssl.com", 116);
    state = label(col, "UNPROTECTED for login", kRed);
    label(col, "Open http://neverssl.com on your phone. The login page appears.");
    label(col, "The VPN starts by itself afterwards.", kGrey, &lv_font_montserrat_12);
    focus(primary(button(f, "Stop, block again", [](lv_event_t *) {
        router_login(false);
        Ui::showVpn();
    }, nullptr, true)));
    shownAt = lv_tick_get();
    poll([](lv_timer_t *) {
        vpn_status_t now;
        vpn_get_status(&now);
        lv_color_t color;
        if (now.state == VPN_LOGIN_OPEN) setText(state, Ui::vpnText(color));
        else if (lv_tick_elaps(shownAt) > 2000) Ui::showVpn();  // the VPN task needs a moment to see the change
    }, 500);
}
}  // namespace

namespace Ui {
std::string vpnText(lv_color_t &color) {
    vpn_status_t v;
    router_status_t r;
    vpn_get_status(&v);
    router_get_status(&r);
    color = r.blocked ? kAmber : kRed;
    const char *end = r.blocked ? ", internet blocked" : ", UNPROTECTED";
    switch (v.state) {
        case VPN_OFF:
            color = kGrey;
            return "VPN off";
        case VPN_NO_UPLINK:
            color = kGrey;
            return "VPN waits for the uplink";
        case VPN_TRUSTED:
            color = kBlue;
            return "trusted network, no VPN";
        case VPN_ON:
            color = kGreen;
            return "VPN on, protected";
        case VPN_SETUP: return std::string("VPN not set up") + end;
        case VPN_REGISTERING: return std::string("VPN registering") + end;
        case VPN_CONNECTING: return std::string("VPN connecting") + end;
        case VPN_UNREACHABLE: return std::string("VPN unreachable") + end;
        case VPN_LOGIN: return std::string("WiFi login needed") + end;
        case VPN_LOGIN_OPEN: {
            color = kRed;
            char t[24];
            snprintf(t, sizeof(t), "%u:%02u", (unsigned)(r.login_ms / 60000), (unsigned)(r.login_ms / 1000 % 60));
            return std::string("UNPROTECTED for login, ") + t;
        }
    }
    return "";
}

void showVpn() {
    section(kPink);
    settings_t s;
    settings_get(&s);
    vpn_status_t v;
    vpn_get_status(&v);
    router_status_t r;
    router_get_status(&r);
    lv_obj_t *c = screen("VPN", showHome);
    state = label(c, "", kWhite, &lv_font_montserrat_16);
    detail = label(c, "", kGrey, &lv_font_montserrat_12);
    error = label(c, "", kRed, &lv_font_montserrat_12);
    login = filled(button(c, "WiFi login", [](lv_event_t *) { showVpnLogin(); }), kAmber);
    lv_obj_add_flag(login, LV_OBJ_FLAG_HIDDEN);
    update = button(c, "Look for new server data", [](lv_event_t *) {
        confirm("New server data?", "t-router asks GitHub for a newer list of VPN servers. This WiFi can see that request. "
                                    "Your devices stay blocked.", "Ask GitHub", [] {
            vpn_update_providers();
            showVpn();
        }, showVpn, false);
    });
    lv_obj_add_flag(update, LV_OBJ_FLAG_HIDDEN);
    fOn = toggle(c, (std::string("VPN: ") + v.provider).c_str(), s.vpn_on);
    lv_obj_add_event_cb(fOn, setOn, LV_EVENT_VALUE_CHANGED, nullptr);
    fLock = toggle(c, "Block internet without VPN", s.vpn_lock);
    lv_obj_add_event_cb(fLock, setLock, LV_EVENT_VALUE_CHANGED, nullptr);
    if (r.uplink == UPLINK_UP) {
        if (r.open_network) label(c, "Open networks always need the VPN.", kGrey, &lv_font_montserrat_12);
        else {
            fTrust = toggle(c, (std::string("Trust ") + r.ssid + " (no VPN)").c_str(), r.trusted);
            lv_obj_add_event_cb(fTrust, setTrust, LV_EVENT_VALUE_CHANGED, nullptr);
        }
    }
    if (s.vpn_kind == VPN_KIND_FILE)
        button(c, "Use the free VPN by Cloudflare", [](lv_event_t *) {
            vpn_status_t now;
            vpn_get_status(&now);
            if (!now.registered) {
                showVpnOffer();
                return;
            }
            vpn_accept_warp();  // accepted when it was registered
            showVpn();
        });
    button(c, "Own WireGuard file", [](lv_event_t *) { showVpnFiles(); });
    if (v.registered)
        button(c, "Delete registration", [](lv_event_t *) {
            confirm("Delete registration?", "Removes t-router's registration at Cloudflare and its keys here, and switches "
                                            "the VPN off. It can be set up again at any time.", "Delete", [] {
                vpn_delete_registration();
                showVpn();
            }, showVpn);
        });
    label(c, "Turn off automatic network switching on your phone. Otherwise it may leave t-router unnoticed and go online "
             "without the VPN.", kGrey, &lv_font_montserrat_12);
    focus(fOn);
    poll(refresh, 300);
    refresh(nullptr);
}

void showVpnFiles() {
    section(kPink);
    files.clear();
    const bool card = SdCard::find(".conf", files);
    lv_obj_t *c = screen("Own WireGuard file", showVpn);
    if (files.empty()) {
        label(c, card ? "No .conf file on the SD card. Put it into the main folder or into /wireguard."
                      : "No SD card found. It must be formatted with FAT32.");
        label(c, "You get such a file from a VPN provider, a FRITZ!Box or your own server.", kGrey, &lv_font_montserrat_12);
        focus(primary(button(c, "Try again", [](lv_event_t *) { showVpnFiles(); })));
        return;
    }
    for (size_t i = 0; i < files.size(); ++i) {
        lv_obj_t *r = listRow(c, files[i].substr(1), "", [](lv_event_t *e) {
            chosen = files[indexOf(e)];
            importFile();
        }, static_cast<int>(i));
        if (!i) focus(r);
    }
}

void showVpnOffer() {
    section(kPink);
    lv_obj_t *f;
    lv_obj_t *c = screen("Free VPN", showHome, &f);
    lv_obj_t *col = qrBeside(c, kTerms, 116);
    label(col, "Free VPN by Cloudflare. No account needed.");
    label(col, "It hides what you do from the WiFi you use. Cloudflare sees your address and which servers you use.", kGrey,
          &lv_font_montserrat_12);
    label(col, "Terms and privacy: scan, or cloudflare.com/application/terms", kGrey, &lv_font_montserrat_12);
    lv_obj_t *no = button(f, "Not now", [](lv_event_t *) {
        settings_t s;
        settings_get(&s);
        s.vpn_asked = true;
        settings_save(&s);
        showHome();
    });
    lv_obj_set_width(no, 90);
    focus(primary(button(f, "Accept and switch on", [](lv_event_t *) {
        vpn_accept_warp();
        showVpn();
    }, nullptr, true)));
}

void showVpnLogin() {
    section(kRed);
    vpn_status_t v;
    vpn_get_status(&v);
    if (v.state == VPN_LOGIN_OPEN) {
        loginOpen();
        return;
    }
    confirm("WiFi login", "This WiFi wants a login on a web page. Until you are logged in, your devices use it without "
                          "VPN, for at most 10 minutes. Close other apps first.", "Log in now", [] {
        router_login(true);
        loginOpen();
    }, showVpn);
}
}  // namespace Ui
