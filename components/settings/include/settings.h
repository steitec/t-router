// All persistent data of t-router. The only place that touches NVS, always in the slot's own
// namespace (nvs_slotN): T-Boot and the other slot share the same NVS partition.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// IP addresses in host byte order
typedef struct {
    char sta_ssid[33];
    char sta_psk[64];  // empty = open network
    bool sta_static;
    uint32_t sta_ip, sta_mask, sta_gw;
    bool ap_on;
    bool ap_hidden;
    bool ap_wpa3;  // WPA2/WPA3 mixed instead of WPA2
    char ap_ssid[33];
    char ap_psk[64];
    uint32_t ap_ip;  // always /24
    uint32_t dns;    // 0 = the uplink's server
    char country[3];
    bool vpn_on;
    bool vpn_lock;    // no internet without VPN
    bool vpn_asked;   // the offer was shown once
    uint32_t vpn_kind;  // vpn_kind_t: which access is used
} settings_t;

void settings_init(void);  // never fails; see settings_error()
void settings_get(settings_t *out);
esp_err_t settings_save(const settings_t *s);
// Why settings cannot be stored, or NULL
const char *settings_error(void);
esp_err_t settings_reset(void);  // erases this slot's namespace only; restart afterwards

esp_err_t settings_load_blob(const char *key, void *data, size_t size);  // size must match exactly
esp_err_t settings_save_blob(const char *key, const void *data, size_t size);

esp_err_t settings_erase_blob(const char *key);

// Networks that need no VPN, by name
bool settings_trusted(const char *ssid);
esp_err_t settings_set_trusted(const char *ssid, bool on);

// WiFi network stored in T-Boot's settings (read only)
bool settings_tboot_wifi(char ssid[33], char psk[64]);

#ifdef __cplusplus
}
#endif
