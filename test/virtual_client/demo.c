// Example data for screenshots: replaces what the screens read, nothing is stored.
#include <lwip/def.h>
#include <string.h>

#include "dhcp_reservations.h"
#include "portmap.h"
#include "router.h"
#include "settings.h"
#include "virtual_client.h"

static bool on;
#define IP(a, b, c, d) (((uint32_t)(a) << 24) | ((b) << 16) | ((c) << 8) | (d))

void __real_settings_get(settings_t *s);
void __wrap_settings_get(settings_t *s) {
    __real_settings_get(s);
    if (!on) return;
    s->sta_ssid[0] = s->sta_psk[0] = 0;
    strcpy(s->ap_ssid, "T-Deck-WiFi");
    strcpy(s->ap_psk, "example-4711");
    s->ap_ip = IP(192, 168, 4, 1);
}
void __real_router_get_status(router_status_t *s);
void __wrap_router_get_status(router_status_t *s) {
    __real_router_get_status(s);
    if (!on) return;
    strcpy(s->ssid, "Hotel Seeblick");
    strcpy(s->ap_ssid, "T-Deck-WiFi");
    s->uplink = UPLINK_UP;
    s->ip = IP(10, 20, 0, 57);
    s->gw = s->dns = IP(10, 20, 0, 1);
    s->ap_ip = IP(192, 168, 4, 1);
    s->conflict_ip = 0;
    s->clients = 3;
    s->rssi = -58;
    s->down_bps = 8400000;
    s->up_bps = 730000;
    s->down_bytes = 412000000;
    s->up_bytes = 38000000;
}
int __wrap_router_get_clients(router_client_t *out, int max) {
    static const router_client_t c[] = {
        {{0x02, 0, 0, 0x12, 0x34, 0x01}, IP(192, 168, 4, 2), "phone", -41, 310000000, 22000000},
        {{0x02, 0, 0, 0x12, 0x34, 0x02}, IP(192, 168, 4, 20), "raspi", -55, 64000000, 12000000},
        {{0x02, 0, 0, 0x12, 0x34, 0x03}, IP(192, 168, 4, 3), "laptop", -49, 38000000, 4000000}};
    extern int __real_router_get_clients(router_client_t *, int);
    if (!on) return __real_router_get_clients(out, max);
    const int n = max < 3 ? max : 3;
    memcpy(out, c, n * sizeof(*c));
    return n;
}
int __wrap_router_scan_results(router_scan_t *out, int max) {
    static const router_scan_t n[] = {{"Hotel Seeblick", -58, false, true}, {"Hotel Guest", -63, true, true},
        {"Cafe am Markt", -74, false, true}, {"Office", -79, false, false}, {"Camping WiFi", -86, true, true}};
    extern int __real_router_scan_results(router_scan_t *, int);
    if (!on) return __real_router_scan_results(out, max);
    const int k = max < 5 ? max : 5;
    memcpy(out, n, k * sizeof(*n));
    return k;
}

void demo_on(void) {
    on = true;
    const uint8_t mac[6] = {0x02, 0, 0, 0x12, 0x34, 0x02};
    struct dhcp_reservation_entry *r = &dhcp_reservations[0];
    memset(r, 0, sizeof(*r));
    memcpy(r->mac, mac, 6);
    r->ip = htonl(IP(192, 168, 4, 20));
    strcpy(r->name, "raspi");
    r->valid = 1;
    portmap_tab[0] = (struct portmap_table_entry){.daddr = r->ip, .mport = 8080, .dport = 80, .proto = PROTO_TCP, .valid = 1};
    portmap_tab[1] = (struct portmap_table_entry){.daddr = r->ip, .mport = 2222, .dport = 22, .proto = PROTO_TCP, .valid = 1};
}
