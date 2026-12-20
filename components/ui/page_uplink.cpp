#include <string.h>

#include "router.h"
#include "router_logic.h"
#include "settings.h"
#include "ui_kit.h"

using namespace Kit;

namespace {
router_scan_t nets[ROUTER_MAX_SCAN];
lv_obj_t *list, *hint;
unsigned seen;

void fill() {
    lv_obj_clean(list);
    const int n = router_scan_results(nets, ROUTER_MAX_SCAN);
    setText(hint, n ? "" : "No network found (the T-Deck only knows 2.4 GHz)");
    for (int i = 0; i < n; ++i) {
        const std::string right = std::string(!nets[i].supported ? "not supported  " : nets[i].open ? "open  " : "") +
                                  std::to_string(nets[i].rssi) + " dBm";
        listRow(list, nets[i].ssid, right, [](lv_event_t *e) {
            const router_scan_t &s = nets[indexOf(e)];
            if (s.supported) Ui::showUplinkEdit(s.ssid, s.open);
            else message("Not supported", "t-router can use open, WPA, WPA2 and WPA3 networks with a password.", Ui::showUplink);
        }, i, !nets[i].supported ? kGrey : nets[i].rssi >= -67 ? kGreen : nets[i].rssi >= -80 ? kAmber : kRed);
    }
}

void tick(lv_timer_t *) {
    router_status_t r;
    router_get_status(&r);
    if (r.scan_count == seen) return;
    seen = r.scan_count;
    fill();
}

// --- editor ---
bool manual, isOpen;
std::string chosen;
lv_obj_t *fSsid, *fPsk, *fStatic, *fIp, *fMask, *fGw, *fError;

void save(lv_event_t *) {
    settings_t s;
    settings_get(&s);
    const std::string ssid = manual ? text(fSsid) : chosen, psk = isOpen ? "" : text(fPsk);
    const char *err = nullptr;
    if (!rl_valid_ssid(ssid.c_str())) err = "The name needs 1 to 32 characters";
    else if (!rl_valid_psk(psk.c_str()) && !((manual || isOpen) && psk.empty())) err = "The password needs 8 to 63 characters";
    s.sta_static = isOn(fStatic);
    if (!err && s.sta_static) {
        if (!rl_parse_ip(text(fIp).c_str(), &s.sta_ip)) err = "IP address: like 192.168.1.50";
        else if (!rl_parse_ip(text(fMask).c_str(), &s.sta_mask) || !rl_valid_netmask(s.sta_mask)) err = "Netmask: like 255.255.255.0";
        else if (!rl_parse_ip(text(fGw).c_str(), &s.sta_gw) || !rl_subnets_overlap(s.sta_ip, s.sta_mask, s.sta_gw, s.sta_mask))
            err = "The gateway must be in the same network";
    }
    if (err) {
        setText(fError, err);
        lv_obj_scroll_to_view(fError, LV_ANIM_OFF);
        return;
    }
    strlcpy(s.sta_ssid, ssid.c_str(), sizeof(s.sta_ssid));
    strlcpy(s.sta_psk, psk.c_str(), sizeof(s.sta_psk));
    settings_save(&s);
    router_apply_uplink();
    Ui::showHome();
}
}  // namespace

namespace Ui {
void showUplink() {
    section(kBlue);
    lv_obj_t *f;
    lv_obj_t *c = screen("Uplink", showHome, &f);
    hint = label(c, "Searching...", kGrey);
    list = lv_obj_create(c);
    lv_obj_set_size(list, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_pad_row(list, 3, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    focus(primary(button(f, LV_SYMBOL_REFRESH " Search", [](lv_event_t *) {
        setText(hint, "Searching...");
        router_scan();
    }, nullptr, true)));
    button(f, "By hand", [](lv_event_t *) { showUplinkEdit(); }, nullptr, true);
    char ssid[33], psk[64];
    if (settings_tboot_wifi(ssid, psk))
        button(f, "T-Boot WiFi", [](lv_event_t *) {
            settings_t s;
            settings_get(&s);
            s.sta_ssid[0] = s.sta_psk[0] = 0;
            settings_save(&s);
            router_apply_uplink();
            showHome();
        }, nullptr, true);
    router_status_t r;
    router_get_status(&r);
    seen = r.scan_count;
    router_scan();
    poll(tick, 200);
}

void showUplinkEdit(const char *ssid, bool open) {
    settings_t s;
    settings_get(&s);
    manual = !ssid;
    isOpen = open;
    chosen = ssid ? ssid : "";
    lv_obj_t *c = screen(manual ? "Uplink by hand" : chosen.c_str(), showUplink);
    if (manual) fSsid = field(c, "Name", s.sta_ssid, nullptr, false, 32);
    const bool known = !strcmp(s.sta_ssid, chosen.c_str()) || manual;
    fPsk = nullptr;
    if (!open) fPsk = field(c, "Password", known ? s.sta_psk : "", manual ? "empty = open" : nullptr, true);
    if (!open) {
        lv_obj_t *show = toggle(c, "Show password", false);
        lv_obj_add_event_cb(show, [](lv_event_t *e) {
            lv_textarea_set_password_mode(fPsk, !isOn(static_cast<lv_obj_t *>(lv_event_get_target(e))));
        }, LV_EVENT_VALUE_CHANGED, nullptr);
    }
    lv_obj_t *go = primary(button(c, "Connect", save));
    fError = label(c, "", kRed);
    char ip[16] = "", mask[16], gw[16] = "";
    if (s.sta_ip) rl_format_ip(s.sta_ip, ip);
    if (s.sta_gw) rl_format_ip(s.sta_gw, gw);
    rl_format_ip(s.sta_mask, mask);
    fStatic = toggle(c, "Fixed IP address (normally off)", s.sta_static && known);
    fIp = field(c, "IP address", ip, "192.168.1.50", false, 15);
    fMask = field(c, "Netmask", mask, nullptr, false, 15);
    fGw = field(c, "Gateway", gw, "192.168.1.1", false, 15);
    focus(manual ? fSsid : open ? go : fPsk);
}
}  // namespace Ui
