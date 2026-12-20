#include "debug_console.h"

#include <driver/usb_serial_jtag.h>
#include <driver/usb_serial_jtag_vfs.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <lvgl.h>
#include <lwip/sockets.h>
#include <stdio.h>
#include <stdlib.h>

#include <string>

#include "dhcp_reservations.h"
#include "portmap.h"
#include "router.h"
#include "router_logic.h"
#include "settings.h"
#include "tdeck.h"
#include "ui.h"

namespace {
std::string line;

void shot() {
    lv_draw_buf_t *b = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_RGB565);
    if (!b) {
        puts("ERR snapshot");
        return;
    }
    printf("SHOT %d %d\n", SCREEN_W, SCREEN_H);
    static char out[SCREEN_W * 4 + 4];
    for (int y = 0; y < SCREEN_H; ++y) {
        const uint16_t *px = reinterpret_cast<const uint16_t *>(b->data + y * b->header.stride);
        for (int x = 0; x < SCREEN_W; ++x) snprintf(out + x * 4, 5, "%04x", px[x]);
        printf("D %s\n", out);
    }
    lv_draw_buf_destroy(b);
    puts("END");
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
    printf("uptime=%lld uplink=%s fail=%d tboot=%d ip=%s gw=%s dns=%s rssi=%d channel=%d conflict=%s\n",
           esp_timer_get_time() / 1000000, names[r.uplink], r.fail, r.from_tboot, ip, gw, dns, r.rssi, r.channel, conflict);
    printf("ap=%d ap_ip=%s clients=%d down=%llu up=%llu scans=%u error=%s\n", r.ap_up, ap, r.clients, r.down_bytes, r.up_bytes,
           r.scan_count, settings_error() ? settings_error() : "none");
    printf("heap_internal=%u min=%u largest=%u psram=%u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    int res = 0, maps = 0;
    for (auto &e : dhcp_reservations) res += e.valid;
    for (auto &e : portmap_tab) maps += e.valid;
    printf("fixed_ips=%d forwards=%d\n", res, maps);
}

// Asks the router's own DNS forwarder, like a connected device would.
void dns(const std::string &host) {
    router_status_t r;
    router_get_status(&r);
    uint8_t q[300] = {0x12, 0x34, 1, 0, 0, 1};
    size_t n = 12;
    for (size_t a = 0; a < host.size();) {
        size_t b = host.find('.', a);
        if (b == std::string::npos) b = host.size();
        q[n++] = static_cast<uint8_t>(b - a);
        while (a < b) q[n++] = static_cast<uint8_t>(host[a++]);
        a = b + 1;
    }
    n += 2;
    q[n++] = 1;  // type A
    q[n++] = 0;
    q[n++] = 1;  // class IN
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    const timeval tv = {3, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_port = htons(53);
    to.sin_addr.s_addr = htonl(r.ap_ip);
    sendto(s, q, n, 0, reinterpret_cast<sockaddr *>(&to), sizeof(to));
    uint8_t a[512];
    const int len = recv(s, a, sizeof(a), 0);
    close(s);
    printf("dns bytes=%d id=%s rcode=%d answers=%d\n", len, len > 2 && a[0] == 0x12 && a[1] == 0x34 ? "ok" : "bad",
           len > 12 ? a[3] & 15 : -1, len > 12 ? a[6] << 8 | a[7] : 0);
}

void run(const std::string &cmd) {
    const size_t sp = cmd.find(' ');
    const std::string name = cmd.substr(0, sp), arg = sp == std::string::npos ? "" : cmd.substr(sp + 1);
    if (name == "shot") {
        shot();
        return;
    }
    if (name == "status") state();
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
    else if (name == "dns") dns(arg);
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
