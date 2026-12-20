#include "router_logic.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define MASK24 0xFFFFFF00u

bool rl_valid_ssid(const char *ssid) {
    if (!ssid) return false;
    const size_t n = strlen(ssid);
    return n >= 1 && n <= 32;
}

bool rl_valid_psk(const char *psk) {
    if (!psk) return false;
    const size_t n = strlen(psk);
    if (n < 8 || n > 63) return false;
    for (size_t i = 0; i < n; i++)
        if (psk[i] < 0x20 || psk[i] > 0x7E) return false;
    return true;
}

// Reads a decimal number of at most max_digits digits; NULL if there is none.
static const char *number(const char *s, int max_digits, uint32_t *value) {
    uint32_t v = 0;
    int n = 0;
    while (*s >= '0' && *s <= '9') {
        if (++n > max_digits) return NULL;
        v = v * 10 + (uint32_t)(*s++ - '0');
    }
    *value = v;
    return n ? s : NULL;
}

bool rl_parse_ip(const char *text, uint32_t *ip) {
    uint32_t result = 0;
    if (!text) return false;
    for (int i = 0; i < 4; i++) {
        uint32_t v;
        if (i && *text++ != '.') return false;
        text = number(text, 3, &v);
        if (!text || v > 255) return false;
        result = result << 8 | v;
    }
    if (*text) return false;
    *ip = result;
    return true;
}

bool rl_parse_port(const char *text, uint16_t *port) {
    uint32_t v;
    if (!text) return false;
    text = number(text, 5, &v);
    if (!text || *text || v < 1 || v > 65535) return false;
    *port = (uint16_t)v;
    return true;
}

void rl_format_ip(uint32_t ip, char out[16]) {
    snprintf(out, 16, "%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 8 & 255),
             (unsigned)(ip & 255));
}

bool rl_valid_netmask(uint32_t mask) {
    const uint32_t inv = ~mask;
    return mask != 0 && (inv & (inv + 1)) == 0;
}

bool rl_subnets_overlap(uint32_t ip_a, uint32_t mask_a, uint32_t ip_b, uint32_t mask_b) {
    const uint32_t m = mask_a & mask_b;
    return (ip_a & m) == (ip_b & m);
}

uint32_t rl_pick_ap_ip(uint32_t uplink_ip, uint32_t uplink_mask, uint32_t current) {
    const uint32_t candidates[] = {current, 0xC0A80401u /* 192.168.4.1 */, 0xC0A82C01u /* 192.168.44.1 */,
                                   0x0A2C0001u /* 10.44.0.1 */};
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++)
        if (!rl_subnets_overlap(uplink_ip, uplink_mask, candidates[i], MASK24)) return candidates[i];
    return current;
}

uint32_t rl_move_ip(uint32_t ip, uint32_t new_ap_ip) { return (new_ap_ip & MASK24) | (ip & ~MASK24); }

bool rl_valid_ap_ip(uint32_t ip) {
    const uint32_t last = ip & 255;
    if (last == 0 || last == 255) return false;
    return ip >> 24 == 10 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8;
}

bool rl_reservation_ok(uint32_t ip, uint32_t ap_ip) {
    const uint32_t last = ip & 255;
    return (ip & MASK24) == (ap_ip & MASK24) && ip != ap_ip && last != 0 && last != 255;
}

uint32_t rl_retry_delay_ms(unsigned attempt) {
    static const uint32_t steps[] = {2000, 5000, 10000, 30000};
    return steps[attempt < 3 ? attempt : 3];
}

int rl_wifi_qr_text(char *out, size_t size, const char *ssid, const char *psk, bool hidden) {
    size_t n = 0;
    const char *parts[] = {"WIFI:T:WPA;S:", ssid, ";P:", psk, hidden ? ";H:true;;" : ";;"};
    for (int i = 0; i < 5; i++) {
        for (const char *p = parts[i]; *p; p++) {
            const bool escape = (i == 1 || i == 3) && strchr("\\;,:\"", *p);
            if (n + (escape ? 2 : 1) >= size) return -1;
            if (escape) out[n++] = '\\';
            out[n++] = *p;
        }
    }
    out[n] = 0;
    return (int)n;
}

void rl_make_psk(char out[RL_PSK_LEN + 1], const uint8_t rnd[RL_PSK_LEN]) {
    static const char chars[] = "abcdefghjkmnpqrstuvwxyz23456789-";  // 32 characters: no bias
    _Static_assert(sizeof(chars) == 33, "32 characters expected");
    for (int i = 0; i < RL_PSK_LEN; i++) out[i] = chars[rnd[i] & 31];
    out[RL_PSK_LEN] = 0;
}

uint32_t rl_rate_bps(uint64_t before, uint64_t now, uint32_t ms) {
    if (now < before || ms == 0) return 0;
    return (uint32_t)((now - before) * 8000 / ms);
}

void rl_format_bytes(uint64_t bytes, char *out, size_t size) {
    static const char *const units[] = {"KB", "MB", "GB", "TB"};
    if (bytes < 1024) {
        snprintf(out, size, "%u B", (unsigned)bytes);
        return;
    }
    double v = (double)bytes / 1024;
    int u = 0;
    while (v >= 1024 && u < 3) {
        v /= 1024;
        u++;
    }
    snprintf(out, size, "%.1f %s", v, units[u]);
}

void rl_format_rate(uint32_t bps, char *out, size_t size) {
    if (bps >= 1000000) snprintf(out, size, "%.1f Mbit/s", bps / 1e6);
    else snprintf(out, size, "%.1f kbit/s", bps / 1e3);
}
