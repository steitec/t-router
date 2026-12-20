#include "debug_console.h"

#include <driver/usb_serial_jtag.h>
#include <driver/usb_serial_jtag_vfs.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <string.h>
#include <lvgl.h>
#include <lwip/def.h>
#include <stdio.h>
#include <stdlib.h>

#include <string>

#include "crash_log.h"
#include "dhcp_reservations.h"
#include "portmap.h"
#include "router.h"
#include "router_logic.h"
#include "settings.h"
#include "tdeck.h"
#include "ui.h"
#include "vpn.h"
#ifdef TROUTER_VIRTUAL_CLIENT
#include "virtual_client.h"
#endif

namespace {
std::string line;

void shot() {
    lv_draw_buf_t *b = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_RGB565);
    if (!b) {
        puts("ERR snapshot");
        return;
    }
    fflush(stdout);
    const vprintf_like_t log = esp_log_set_vprintf([](const char *, va_list) { return 0; });  // no log lines in the picture
    printf("SHOT %d %d\n", SCREEN_W, SCREEN_H);
    static char out[SCREEN_W * 4 + 4];
    for (int y = 0; y < SCREEN_H; ++y) {
        const uint16_t *px = reinterpret_cast<const uint16_t *>(b->data + y * b->header.stride);
        for (int x = 0; x < SCREEN_W; ++x) snprintf(out + x * 4, 5, "%04x", px[x]);
        printf("D %s\n", out);
    }
    lv_draw_buf_destroy(b);
    puts("END");
    esp_log_set_vprintf(log);
}

void state() {
    router_status_t r;
    router_get_status(&r);
    char ip[16], gw[16], dns[16], ap[16], conflict[16];
    rl_format_ip(r.ip, ip);
    rl_format_ip(r.gw, gw);
    rl_format_ip(r.dns, dns);
    rl_format_ip(r.ap_ip, ap);
    rl_format_ip(r.conflict_ip, conflict);
    static const char *const names[] = {"off", "connecting", "getting_ip", "up", "waiting"};
    printf("asleep=%d charging=%d\ncrash=%s\n", PowerSave::asleep(), Power::charging(), crash_log_last());
    printf("uptime=%lld uplink=%s fail=%d tboot=%d ip=%s gw=%s dns=%s rssi=%d channel=%d conflict=%s\n",
           esp_timer_get_time() / 1000000, names[r.uplink], r.fail, r.from_tboot, ip, gw, dns, r.rssi, r.channel, conflict);
    printf("ap=%d ap_ip=%s clients=%d down=%llu up=%llu scans=%u error=%s\n", r.ap_up, ap, r.clients, r.down_bytes, r.up_bytes,
           r.scan_count, settings_error() ? settings_error() : "none");
    printf("heap_internal=%u min=%u largest=%u psram=%u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    vpn_status_t v;
    vpn_get_status(&v);
    static const char *const vpn[] = {"off", "no_uplink", "trusted", "setup", "registering", "connecting", "on", "login",
                                      "login_open", "unreachable"};
    printf("vpn=%s blocked=%d tunnel=%d trusted=%d login_ms=%u error=%s\n", vpn[v.state], r.blocked, r.tunnel, r.trusted,
           (unsigned)r.login_ms, v.error);
    uint8_t mac[6] = {}, real[6] = {};
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    esp_read_mac(real, ESP_MAC_WIFI_STA);
    printf("private_mac=%d\n", memcmp(mac, real, 6) != 0);
    int res = 0, maps = 0;
    for (auto &e : dhcp_reservations) res += e.valid;
    for (auto &e : portmap_tab) maps += e.valid;
    printf("fixed_ips=%d forwards=%d\n", res, maps);
}

void tasks() {  // smallest free stack of every task
    static TaskStatus_t list[40];
    const UBaseType_t n = uxTaskGetSystemState(list, 40, nullptr);
    for (UBaseType_t i = 0; i < n; ++i) printf("%s=%u ", list[i].pcTaskName, (unsigned)list[i].usStackHighWaterMark);
    puts("");
}

void run(const std::string &cmd) {
    const size_t sp = cmd.find(' ');
    const std::string name = cmd.substr(0, sp), arg = sp == std::string::npos ? "" : cmd.substr(sp + 1);
    if (name == "shot") {
        shot();
        return;
    }
    if (name == "status") state();
    else if (name == "tasks") tasks();
    else if (name == "key") {
        std::string k;
        for (size_t i = 0; i < arg.size(); ++i) {
            if (arg[i] == '\\' && i + 1 < arg.size()) {
                ++i;
                k += arg[i] == 'n' ? '\r' : arg[i] == 'b' ? '\b' : arg[i];
            } else k += arg[i];
        }
        Input::injectKeys(k.c_str());
    } else if (name == "tb") Input::injectTrackball(arg == "up" ? -1 : 1);
    else if (name == "click") Input::injectClick(80);
#ifdef TROUTER_VIRTUAL_CLIENT
    else if (name == "crash") abort();
    else if (name == "hang") for (;;) vTaskDelay(1000);
    else if (name == "demo") demo_on();
    else if (name == "vpn") {  // without the screens
        settings_t s;
        settings_get(&s);
        router_status_t r;
        router_get_status(&r);
        if (arg == "accept") vpn_accept_warp();
        else if (arg == "delete") vpn_delete_registration();
        else if (arg == "trust" || arg == "untrust") settings_set_trusted(r.ssid, arg == "trust"), router_apply_vpn();
        else if (arg == "login" || arg == "nologin") router_login(arg == "login");
        else {
            if (arg == "on" || arg == "off") s.vpn_on = arg == "on";
            if (arg == "lock" || arg == "nolock") s.vpn_lock = arg == "lock";
            settings_save(&s);
            vpn_apply();
        }
    }
    else if (name == "vc") virtual_client_command(arg.c_str());
#endif
    else if (name == "clearcrash") crash_log_clear();
    else if (name == "reconnect") router_apply_uplink();
    else if (name == "show") {
        if (arg == "home") Ui::showHome();
        else if (arg == "uplink") Ui::showUplink();
        else if (arg == "hand") Ui::showUplinkEdit();
        else if (arg == "wifi") Ui::showWifi();
        else if (arg == "qr") Ui::showQr();
        else if (arg == "devices") Ui::showDevices();
        else if (arg == "ports") Ui::showPorts();
        else if (arg == "more") Ui::showMore();
        else if (arg == "fixed") Ui::showReservations();
        else if (arg == "about") Ui::showAbout();
        else if (arg == "vpn") Ui::showVpn();
        else if (arg == "files") Ui::showVpnFiles();
        else if (arg == "offer") Ui::showVpnOffer();
        else if (arg == "login") Ui::showVpnLogin();
        else {
            puts("ERR unknown screen");
            return;
        }
    } else {
        puts("ERR unknown command");
        return;
    }
    puts("OK");
}
}  // namespace

namespace DebugConsole {
void begin() {
    usb_serial_jtag_driver_config_t c = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    c.tx_buffer_size = 4096;
    if (usb_serial_jtag_driver_install(&c) == ESP_OK) usb_serial_jtag_vfs_use_driver();
#ifdef TROUTER_VIRTUAL_CLIENT
    virtual_client_boot();
#endif
}

void poll() {
    uint8_t buf[64];
    const int n = usb_serial_jtag_read_bytes(buf, sizeof(buf), 0);
    for (int i = 0; i < n; ++i) {
        if (buf[i] != '\n' && buf[i] != '\r') {
            if (line.size() < 200) line += static_cast<char>(buf[i]);
        } else if (!line.empty()) {
            const std::string cmd = line;
            line.clear();
            run(cmd);
        }
    }
}
}  // namespace DebugConsole
