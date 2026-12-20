#include <string.h>

#include "router.h"
#include "router_logic.h"
#include "settings.h"
#include "ui_kit.h"

using namespace Kit;

namespace {
lv_obj_t *fOn, *fSsid, *fPsk, *fHidden, *fWpa3, *fIp, *fError;

void save(lv_event_t *) {
    settings_t s;
    settings_get(&s);
    uint32_t ip = 0;
    const std::string ssid = text(fSsid), psk = text(fPsk);
    const char *err = nullptr;
    if (!rl_valid_ssid(ssid.c_str())) err = "The name needs 1 to 32 characters";
    else if (!rl_valid_psk(psk.c_str())) err = "The password needs 8 to 63 characters";
    else if (!rl_parse_ip(text(fIp).c_str(), &ip) || !rl_valid_ap_ip(ip)) err = "Router IP: private address like 192.168.4.1";
    if (err) {
        setText(fError, err);
        lv_obj_scroll_to_view(fError, LV_ANIM_OFF);
        return;
    }
    s.ap_on = isOn(fOn);
    s.ap_hidden = isOn(fHidden);
    s.ap_wpa3 = isOn(fWpa3);
    strlcpy(s.ap_ssid, ssid.c_str(), sizeof(s.ap_ssid));
    strlcpy(s.ap_psk, psk.c_str(), sizeof(s.ap_psk));
    const bool moved = ip != s.ap_ip;
    settings_save(&s);
    if (moved) router_move_ap(ip);  // also restarts the WiFi
    else router_apply_ap();
    Ui::showHome();
}
}  // namespace

namespace Ui {
void showWifi() {
    section(kTeal);
    settings_t s;
    settings_get(&s);
    router_status_t r;
    router_get_status(&r);
    lv_obj_t *f;
    lv_obj_t *c = screen("My WiFi", showHome, &f);
    fSsid = field(c, "Name", s.ap_ssid, nullptr, false, 32);
    fPsk = field(c, "Password", s.ap_psk);
    fError = label(c, r.clients ? "Saving disconnects " + std::to_string(r.clients) + (r.clients == 1 ? " device" : " devices") +
                                      " for a moment" : "", kAmber, &lv_font_montserrat_12);
    fOn = toggle(c, "Switched on", s.ap_on);
    fWpa3 = toggle(c, "Allow WPA3 too", s.ap_wpa3);
    fHidden = toggle(c, "Hide the name", s.ap_hidden);
    char ip[16];
    rl_format_ip(s.ap_ip, ip);
    fIp = field(c, "Router IP", ip, nullptr, false, 15);
    focus(button(f, "QR code", [](lv_event_t *) { showQr(); }, nullptr, true));
    primary(button(f, "Save", save, nullptr, true));
}

void showQr() {
    section(kTeal);
    settings_t s;
    settings_get(&s);
    lv_obj_t *c = screen("Connect a device", showWifi);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    char t[200];
    lv_obj_t *qr = lv_qrcode_create(c);
    lv_qrcode_set_size(qr, 176);
    lv_obj_set_style_border_color(qr, kWhite, 0);
    lv_obj_set_style_border_width(qr, 8, 0);
    const int n = rl_wifi_qr_text(t, sizeof(t), s.ap_ssid, s.ap_psk, s.ap_hidden);
    if (n > 0) lv_qrcode_update(qr, t, n);
    lv_obj_t *col = lv_obj_create(c);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_height(col, lv_pct(100));
    lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(col, 0, 0);
    lv_obj_set_style_pad_all(col, 4, 0);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    label(col, "Name", kGrey, &lv_font_montserrat_12);
    label(col, s.ap_ssid);
    label(col, "Password", kGrey, &lv_font_montserrat_12);
    label(col, s.ap_psk);
}
}  // namespace Ui
