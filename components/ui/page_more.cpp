#include <ctype.h>
#include <esp_app_desc.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <string.h>

#include "TBootApi.h"
#include "crash_log.h"
#include "router.h"
#include "router_logic.h"
#include "settings.h"
#include "ui_kit.h"

using namespace Kit;

namespace {
lv_obj_t *fCountry, *fDns, *fError;

void save(lv_event_t *) {
    settings_t s;
    settings_get(&s);
    const std::string dns = text(fDns);
    std::string cc = text(fCountry);
    for (char &c : cc) c = static_cast<char>(toupper(c));
    uint32_t ip = 0;
    if (!dns.empty() && !rl_parse_ip(dns.c_str(), &ip)) {
        setText(fError, "DNS server: like 9.9.9.9, or empty");
        return;
    }
    if (router_set_country(cc.c_str()) != ESP_OK) {
        setText(fError, "Unknown country code");
        return;
    }
    strlcpy(s.country, cc.c_str(), sizeof(s.country));
    s.dns = ip;
    settings_save(&s);
    router_apply_dns();
    Ui::showHome();
}
}  // namespace

namespace Ui {
void showMore() {
    section(kGreen);
    settings_t s;
    settings_get(&s);
    lv_obj_t *c = screen("More", showHome);
    lv_obj_t *first = button(c, "Fixed IPs", [](lv_event_t *) { showReservations(); });
    char dns[16] = "";
    if (s.dns) rl_format_ip(s.dns, dns);
    fDns = field(c, "DNS server", dns, "from the uplink", false, 15);
    fCountry = field(c, "Country", s.country, nullptr, false, 2);
    primary(button(c, "Save", save));
    fError = label(c, "", kRed, &lv_font_montserrat_12);
    button(c, "About", [](lv_event_t *) { showAbout(); });
    lv_obj_t *reset = button(c, "Reset settings", [](lv_event_t *) {
        confirm("Reset settings?", "Deletes all settings of t-router in this slot: networks, fixed IPs and port forwards. "
                                   "T-Boot and the other slot are not touched.", "Reset", [] {
            if (settings_reset() == ESP_OK) esp_restart();
            else message("Reset", "The settings could not be deleted.", showMore);
        }, showMore);
    });
    lv_obj_set_style_text_color(reset, kRed, 0);
    if (esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "tbstate"))
        button(c, LV_SYMBOL_LEFT " Back to T-Boot", [](lv_event_t *) { tbootReturnToLauncher(); });
    focus(first);
}

void showAbout() {
    lv_obj_t *c = screen("About", showMore);
    const int slot = tbootActiveSlot();
    focus(button(c, "Back", [](lv_event_t *) { showMore(); }));
    label(c, std::string("t-router ") + esp_app_get_description()->version + (slot >= 0 ? ", slot " + std::to_string(slot + 1) : ""),
          kWhite, &lv_font_montserrat_16);
    label(c, "Free memory  " + std::to_string(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024) + " KB internal, " +
                 std::to_string(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024) + " KB PSRAM", kGrey);
    if (crash_log_last()[0]) label(c, std::string("Last crash: ") + crash_log_last(), kAmber, &lv_font_montserrat_12);
    label(c, "MIT License, (c) 2026 Ralf Steinert\n"
             "Port forwards, fixed IPs and counters: (c) 2026 martin-ger, MIT "
             "(github.com/martin-ger/esp32_ethernet_router)\n"
             "WireGuard: (c) 2021 Daniel Hope, Kenta Ida, BSD-3-Clause\n"
             "DHCP server, ESP-IDF: Espressif Systems, Apache 2.0\n"
             "LVGL: LVGL Kft, MIT\n"
             "QR Code generator: Project Nayuki, MIT", kGrey, &lv_font_montserrat_12);
}
}  // namespace Ui
