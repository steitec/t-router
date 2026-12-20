// Router core: uplink (WiFi client), own WiFi (access point), NAT. All functions may be called from
// any task; the work happens in the router's own task. IP addresses are in host byte order.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ROUTER_MAX_CLIENTS 8
#define ROUTER_MAX_SCAN 32

typedef enum {
    UPLINK_OFF,         // no network chosen
    UPLINK_CONNECTING,
    UPLINK_GETTING_IP,
    UPLINK_UP,
    UPLINK_WAITING,     // until the next attempt; see fail
} uplink_state_t;

typedef enum { FAIL_NONE, FAIL_PASSWORD, FAIL_NOT_FOUND, FAIL_NO_IP, FAIL_LOST } uplink_fail_t;

typedef struct {
    uplink_state_t uplink;
    uplink_fail_t fail;
    char ssid[33];
    bool from_tboot;  // network from T-Boot's settings
    int rssi;
    uint32_t ip, mask, gw, dns;
    uint32_t retry_in_ms;
    uint32_t conflict_ip;  // != 0: both networks use the same addresses; suggested router address
    bool ap_up;
    char ap_ssid[33];
    uint32_t ap_ip;
    int channel;
    int clients;
    uint32_t down_bps, up_bps;
    uint64_t down_bytes, up_bytes;
    bool scanning;
    bool open_network;    // the uplink has no password
    bool trusted;         // needs no VPN
    bool blocked;         // devices have no internet until the VPN is up
    bool tunnel;          // traffic goes through the VPN
    uint32_t login_ms;    // != 0: internet open without VPN for a login page, remaining time
    unsigned uplink_count;  // increases every time the uplink comes up
    unsigned scan_count;  // increases with every finished scan
} router_status_t;

typedef struct {
    uint8_t mac[6];
    uint32_t ip;  // 0 = not known yet
    char name[33];
    int rssi;
    uint64_t down_bytes, up_bytes;
} router_client_t;

typedef struct {
    char ssid[33];
    int rssi;
    bool open;
    bool supported;  // false: WPA2-Enterprise, WEP
} router_scan_t;

void router_start(void);
void router_get_status(router_status_t *out);
int router_get_clients(router_client_t *out, int max);

void router_apply_uplink(void);  // after settings_save(): reconnect
void router_apply_ap(void);      // after settings_save(): restart the own WiFi
void router_apply_dns(void);
void router_apply_vpn(void);  // after settings_save() or settings_set_trusted()
#define ROUTER_LOGIN_MS (10 * 60000)
void router_login(bool open);  // open the internet for a login page for at most ROUTER_LOGIN_MS
// The VPN is usable (tunnel: its interface, dns in host byte order) or gone (NULL). Waits until it applies.
struct netif;
void router_set_tunnel(struct netif *tunnel, uint32_t dns, uint16_t mss);
esp_err_t router_set_country(const char *code);  // two letters; not stored
// Change the router address; reservations and port forwards move along. Disconnects all devices.
esp_err_t router_move_ap(uint32_t new_ip);

void router_scan(void);
int router_scan_results(router_scan_t *out, int max);  // strongest first, every name once

#ifdef __cplusplus
}
#endif
