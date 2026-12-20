#include "settings.h"

#include <esp_log.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <string.h>

#include "TBootApi.h"
#include "router_logic.h"

static const char *TAG = "settings";
static settings_t current;
static SemaphoreHandle_t mutex;
static const char *error;
static char trusted[4][33];  // newest first

static void readStr(nvs_handle_t h, const char *key, char *out, size_t size) {
    char buf[65];
    size_t len = sizeof(buf);
    if (nvs_get_str(h, key, buf, &len) == ESP_OK && len <= size) memcpy(out, buf, len);
}
static void readBool(nvs_handle_t h, const char *key, bool &v) {
    uint8_t b;
    if (nvs_get_u8(h, key, &b) == ESP_OK) v = b != 0;
}

static void defaults(settings_t &s) {
    memset(&s, 0, sizeof(s));
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s.ap_ssid, sizeof(s.ap_ssid), "T-Deck-%02X%02X", mac[4], mac[5]);
    s.ap_on = true;
    s.vpn_lock = true;
    s.ap_ip = 0xC0A80401;  // 192.168.4.1
    s.sta_mask = 0xFFFFFF00;
    strcpy(s.country, "DE");
}

static esp_err_t write(const settings_t &s) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(tbootNvsNamespace(), NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    const struct { const char *key; const char *value; } strings[] = {
        {"sta_ssid", s.sta_ssid}, {"sta_psk", s.sta_psk}, {"ap_ssid", s.ap_ssid}, {"ap_psk", s.ap_psk}, {"country", s.country}};
    const struct { const char *key; bool value; } flags[] = {
        {"sta_static", s.sta_static}, {"ap_on", s.ap_on}, {"ap_hidden", s.ap_hidden}, {"ap_wpa3", s.ap_wpa3},
        {"vpn_on", s.vpn_on}, {"vpn_lock", s.vpn_lock}, {"vpn_asked", s.vpn_asked}};
    const struct { const char *key; uint32_t value; } numbers[] = {
        {"sta_ip", s.sta_ip}, {"sta_mask", s.sta_mask}, {"sta_gw", s.sta_gw}, {"ap_ip", s.ap_ip}, {"dns", s.dns},
        {"vpn_kind", s.vpn_kind}};
    for (auto &e : strings) if (err == ESP_OK) err = nvs_set_str(h, e.key, e.value);
    for (auto &e : flags) if (err == ESP_OK) err = nvs_set_u8(h, e.key, e.value);
    for (auto &e : numbers) if (err == ESP_OK) err = nvs_set_u32(h, e.key, e.value);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static void setError(esp_err_t err) {
    error = err == ESP_OK ? nullptr
            : err == ESP_ERR_NVS_NOT_ENOUGH_SPACE ? "Settings memory is full"
                                                  : "Settings cannot be stored";
    if (err != ESP_OK) ESP_LOGE(TAG, "%s (0x%x)", error, err);
}

void settings_init(void) {
    mutex = xSemaphoreCreateMutex();
    // A damaged or full NVS is reported, never erased: it also holds the data of T-Boot and the other slot.
    const esp_err_t init = nvs_flash_init();
    settings_t s;
    defaults(s);
    nvs_handle_t h;
    if (init == ESP_OK && nvs_open(tbootNvsNamespace(), NVS_READONLY, &h) == ESP_OK) {
        readStr(h, "sta_ssid", s.sta_ssid, sizeof(s.sta_ssid));
        readStr(h, "sta_psk", s.sta_psk, sizeof(s.sta_psk));
        readStr(h, "ap_ssid", s.ap_ssid, sizeof(s.ap_ssid));
        readStr(h, "ap_psk", s.ap_psk, sizeof(s.ap_psk));
        readStr(h, "country", s.country, sizeof(s.country));
        readBool(h, "sta_static", s.sta_static);
        readBool(h, "ap_on", s.ap_on);
        readBool(h, "ap_hidden", s.ap_hidden);
        readBool(h, "ap_wpa3", s.ap_wpa3);
        readBool(h, "vpn_on", s.vpn_on);
        readBool(h, "vpn_lock", s.vpn_lock);
        readBool(h, "vpn_asked", s.vpn_asked);
        nvs_get_u32(h, "vpn_kind", &s.vpn_kind);
        nvs_get_u32(h, "sta_ip", &s.sta_ip);
        nvs_get_u32(h, "sta_mask", &s.sta_mask);
        nvs_get_u32(h, "sta_gw", &s.sta_gw);
        nvs_get_u32(h, "ap_ip", &s.ap_ip);
        nvs_get_u32(h, "dns", &s.dns);
        nvs_close(h);
    }
    // Another firmware may have used this slot's namespace before: check what was read.
    settings_t d;
    defaults(d);
    if (!rl_valid_ssid(s.ap_ssid)) strcpy(s.ap_ssid, d.ap_ssid);
    if (!rl_valid_ap_ip(s.ap_ip)) s.ap_ip = d.ap_ip;
    if (s.sta_static && (!s.sta_ip || !rl_valid_netmask(s.sta_mask))) s.sta_static = false;
    if (strlen(s.country) != 2) strcpy(s.country, d.country);
    esp_err_t err = init;
    if (!rl_valid_psk(s.ap_psk)) {
        uint8_t rnd[RL_PSK_LEN];
        esp_fill_random(rnd, sizeof(rnd));
        rl_make_psk(s.ap_psk, rnd);
        if (err == ESP_OK) err = write(s);
    }
    setError(err);
    current = s;
    if (init != ESP_OK || settings_load_blob("trusted", trusted, sizeof(trusted)) != ESP_OK) memset(trusted, 0, sizeof(trusted));
    for (auto &t : trusted) t[32] = 0;
}

void settings_get(settings_t *out) {
    xSemaphoreTake(mutex, portMAX_DELAY);
    *out = current;
    xSemaphoreGive(mutex);
}

esp_err_t settings_save(const settings_t *s) {
    xSemaphoreTake(mutex, portMAX_DELAY);
    current = *s;  // applies until the restart even if it cannot be stored
    const esp_err_t err = write(*s);
    setError(err);
    xSemaphoreGive(mutex);
    return err;
}

const char *settings_error(void) { return error; }

esp_err_t settings_reset(void) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(tbootNvsNamespace(), NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_erase_all(h);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t settings_load_blob(const char *key, void *data, size_t size) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(tbootNvsNamespace(), NVS_READONLY, &h);
    if (err != ESP_OK) return err;
    size_t len = 0;
    err = nvs_get_blob(h, key, nullptr, &len);
    if (err == ESP_OK && len != size) err = ESP_ERR_NVS_INVALID_LENGTH;
    if (err == ESP_OK) err = nvs_get_blob(h, key, data, &len);
    nvs_close(h);
    return err;
}

esp_err_t settings_save_blob(const char *key, const void *data, size_t size) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(tbootNvsNamespace(), NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, key, data, size);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    setError(err);
    return err;
}

esp_err_t settings_erase_blob(const char *key) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(tbootNvsNamespace(), NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_erase_key(h, key);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

bool settings_trusted(const char *ssid) {
    bool found = false;
    xSemaphoreTake(mutex, portMAX_DELAY);
    for (auto &t : trusted) found |= ssid[0] && !strcmp(t, ssid);
    xSemaphoreGive(mutex);
    return found;
}

esp_err_t settings_set_trusted(const char *ssid, bool on) {
    char list[4][33] = {};
    int n = 0;
    xSemaphoreTake(mutex, portMAX_DELAY);
    if (on) strlcpy(list[n++], ssid, 33);
    for (auto &t : trusted)
        if (n < 4 && t[0] && strcmp(t, ssid)) strlcpy(list[n++], t, 33);
    memcpy(trusted, list, sizeof(trusted));
    xSemaphoreGive(mutex);
    return settings_save_blob("trusted", list, sizeof(list));
}

bool settings_tboot_wifi(char ssid[33], char psk[64]) {
    ssid[0] = psk[0] = 0;
    nvs_handle_t h;
    if (nvs_open("tboot_wifi", NVS_READONLY, &h) != ESP_OK) return false;
    readStr(h, "ssid", ssid, 33);
    readStr(h, "pass", psk, 64);
    nvs_close(h);
    return rl_valid_ssid(ssid);
}
