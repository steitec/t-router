#include "router.h"
#include "router_logic.h"
#include "settings.h"
#include "tdeck.h"
#include "ui_kit.h"

using namespace Kit;

namespace {
lv_obj_t *upName, *upInfo, *apName, *apInfo, *down, *up, *vpnRow, *vpnLabel, *note;

std::string ip(uint32_t v) {
    char s[16];
    rl_format_ip(v, s);
    return s;
}

std::string uplinkText(const router_status_t &r, lv_color_t &color) {
    const std::string wait = r.retry_in_ms ? ", again in " + std::to_string(r.retry_in_ms / 1000 + 1) + " s" : "";
    color = kAmber;
    switch (r.uplink) {
        case UPLINK_OFF: return "not set up";
        case UPLINK_UP:
            color = kGreen;
            return ip(r.ip) + "   " + std::to_string(r.rssi) + " dBm";
        case UPLINK_GETTING_IP: return r.fail == FAIL_NO_IP ? "connected, but no IP address" : "getting an address...";
        case UPLINK_CONNECTING:
            if (r.fail == FAIL_NONE) return "connecting...";
            break;
        case UPLINK_WAITING: break;
    }
    if (r.fail == FAIL_PASSWORD) color = kRed;
    return (r.fail == FAIL_PASSWORD    ? "wrong password?"
            : r.fail == FAIL_NOT_FOUND ? "network not found"
            : r.fail == FAIL_LOST      ? "connection lost"
                                       : "connecting...") + wait;
}

void refresh(lv_timer_t *) {
    router_status_t r;
    router_get_status(&r);
    static uint32_t dismissed;
    if (!r.conflict_ip) dismissed = 0;
    else if (dismissed != r.ip && !PowerSave::asleep()) {
        dismissed = r.ip;  // ask once per address; the note stays
        Ui::showConflict();
        return;
    }
    lv_color_t color;
    const std::string info = uplinkText(r, color);
    setText(upName, r.ssid[0] ? r.ssid : "-");
    setText(upInfo, info);
    lv_obj_set_style_text_color(upInfo, color, 0);
    setText(apName, r.ap_ssid);
    setText(apInfo, r.ap_up ? ip(r.ap_ip) + "   " + std::to_string(r.clients) + (r.clients == 1 ? " device" : " devices") +
                                  "   ch " + std::to_string(r.channel)
                            : "off");
    lv_obj_set_style_text_color(apInfo, r.ap_up ? kGreen : kAmber, 0);
    char a[20], b[20];
    rl_format_rate(r.down_bps, a, sizeof(a));
    rl_format_rate(r.up_bps, b, sizeof(b));
    setText(down, std::string(LV_SYMBOL_DOWN " ") + a);
    setText(up, std::string(LV_SYMBOL_UP " ") + b);
    const char *err = settings_error();
    setText(note, err ? err : r.conflict_ip ? "Both networks use the same addresses" : "");
    setText(vpnLabel, Ui::vpnText(color));
    lv_obj_set_style_border_color(vpnRow, color, 0);
    lv_obj_set_style_text_color(vpnLabel, color, 0);
    // Offer the VPN once, as soon as there is internet. Not over the question about the addresses.
    settings_t s;
    settings_get(&s);
    if (!s.vpn_asked && !s.vpn_on && r.uplink == UPLINK_UP && !r.conflict_ip && !PowerSave::asleep()) Ui::showVpnOffer();
}

lv_obj_t *block(lv_obj_t *parent, const char *title, lv_color_t color, lv_obj_t **name, lv_obj_t **info) {
    label(parent, title, color, &lv_font_montserrat_12);
    *name = label(parent, "", kWhite, &lv_font_montserrat_16);
    lv_label_set_long_mode(*name, LV_LABEL_LONG_DOT);
    lv_obj_set_height(*name, 20);
    *info = label(parent, "");
    return *info;
}
}  // namespace

namespace Ui {
void begin() {
    lv_display_t *d = lv_display_get_default();
    lv_display_set_theme(d, lv_theme_default_init(d, kTeal, kBlue, true, &lv_font_montserrat_14));
    settings_t s;
    settings_get(&s);
    char ssid[33], psk[64];
    // First start without any known network: straight to the scan.
    if (!s.sta_ssid[0] && !settings_tboot_wifi(ssid, psk)) showUplink();
    else showHome();
}

void showHome() {
    section(kTeal);
    lv_obj_t *f;
    lv_obj_t *c = screen("t-router", nullptr, &f);
    lv_obj_set_style_pad_row(c, 1, 0);
    block(c, "UPLINK", kBlue, &upName, &upInfo);
    block(c, "MY WIFI", kTeal, &apName, &apInfo);
    vpnRow = listRow(c, "VPN", "", [](lv_event_t *) { showVpn(); }, 0);
    lv_obj_set_style_pad_all(vpnRow, 5, 0);
    vpnLabel = lv_obj_get_child(vpnRow, 0);
    twoLabels(c, &down, kGreen, &up, kAmber);
    note = label(c, "", kRed, &lv_font_montserrat_12);
    focus(filled(button(f, "Uplink", [](lv_event_t *) { showUplink(); }, nullptr, true), kBlue));
    filled(button(f, "WiFi", [](lv_event_t *) { showWifi(); }, nullptr, true), kTeal);
    filled(button(f, "Devices", [](lv_event_t *) { showDevices(); }, nullptr, true), kViolet);
    filled(button(f, "Ports", [](lv_event_t *) { showPorts(); }, nullptr, true), kAmber);
    filled(button(f, "More", [](lv_event_t *) { showMore(); }, nullptr, true), kGreen);
    poll(refresh, 500);
    refresh(nullptr);
}

void showConflict() {
    router_status_t r;
    router_get_status(&r);
    static uint32_t suggestion;
    suggestion = r.conflict_ip;
    if (!suggestion) {
        showHome();
        return;
    }
    if (rl_subnets_overlap(r.ip, r.mask, suggestion, 0xFFFFFF00)) {
        message("Same addresses", "The uplink uses all private address ranges that t-router knows. Set another router IP "
                                  "under WiFi.", showHome);
        return;
    }
    confirm("Same addresses",
            "The uplink and your own WiFi both use " + ip(r.ap_ip) + ". Devices cannot reach the internet this way.\n"
            "Change your WiFi to " + ip(suggestion) + "? Fixed IPs and port forwards move along, devices reconnect.",
            "Change", [] {
                router_move_ap(suggestion);
                showHome();
            }, showHome, false);
}
}  // namespace Ui
