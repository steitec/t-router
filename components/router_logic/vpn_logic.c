#include "vpn_logic.h"

#include <stdio.h>
#include <string.h>

bool vl_want_tunnel(const vl_input_t *in) { return in->on && in->uplink_up && !in->trusted && !in->login; }

bool vl_tunnel_only(const vl_input_t *in) {
    if (!in->on || !in->lock) return false;
    return !(in->uplink_up && (in->trusted || in->login));  // without an uplink we do not know the next network
}

static bool is_private(uint32_t ip) {
    return ip >> 24 == 10 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8;
}

bool vl_packet_ok(bool tunnel_only, bool via_tunnel, uint32_t dst, uint32_t ap_ip, uint32_t uplink_ip,
                  uint32_t uplink_mask, bool forward_reply) {
    if (!tunnel_only || via_tunnel) return true;
    if ((dst ^ ap_ip) <= 0xFF || dst == 0xFFFFFFFF || dst >> 28 == 0xE) return true;  // own network
    // Answers to port forwards. A hostile WiFi may declare public addresses as its local network.
    return forward_reply && uplink_ip && !((dst ^ uplink_ip) & uplink_mask) && is_private(dst);
}

void vl_clamp_mss(uint8_t *ip, size_t len, uint16_t mss) {
    if (len < 40 || ip[0] >> 4 != 4 || ip[9] != 6 || (ip[6] & 0x1F) || ip[7]) return;
    const size_t ihl = (ip[0] & 15) * 4u;
    if (ihl < 20 || len < ihl + 20) return;
    uint8_t *t = ip + ihl;
    const size_t hl = (t[12] >> 4) * 4u;
    if (!(t[13] & 2) || hl < 20 || len < ihl + hl) return;
    for (size_t i = 20; i < hl && t[i];) {
        if (t[i] == 1) {
            i++;
            continue;
        }
        if (i + 1 >= hl || t[i + 1] < 2 || i + t[i + 1] > hl) return;
        if (t[i] == 2 && t[i + 1] == 4) {
            const uint16_t old = (uint16_t)(t[i + 2] << 8 | t[i + 3]);
            if (old <= mss) return;
            // The option may start at an odd offset: its bytes then count swapped in the checksum.
            const bool odd = i & 1;
            const uint16_t a = odd ? (uint16_t)(old >> 8 | old << 8) : old;
            const uint16_t b = odd ? (uint16_t)(mss >> 8 | mss << 8) : mss;
            uint32_t sum = (uint32_t)(uint16_t)~(t[16] << 8 | t[17]) + (uint16_t)~a + b;
            sum = (sum & 0xFFFF) + (sum >> 16);
            sum = (sum & 0xFFFF) + (sum >> 16);
            sum = (uint16_t)~sum;
            t[i + 2] = (uint8_t)(mss >> 8);
            t[i + 3] = (uint8_t)mss;
            t[16] = (uint8_t)(sum >> 8);
            t[17] = (uint8_t)sum;
            return;
        }
        i += t[i + 1];
    }
}

void vl_private_mac(const uint8_t hash[6], uint8_t mac[6]) {
    memcpy(mac, hash, 6);
    mac[0] = (uint8_t)((mac[0] & 0xFC) | 2);  // one device, locally administered
}

vl_probe_t vl_probe(int http_status) {
    return http_status <= 0 ? PROBE_NO_ANSWER : http_status == 204 ? PROBE_INTERNET : PROBE_LOGIN;
}

int64_t vl_http_date(const char *text) {
    int day, year, h, m, s;
    char month[4];
    if (!text || sscanf(text, "%*3s, %2d %3s %4d %2d:%2d:%2d GMT", &day, month, &year, &h, &m, &s) != 6) return 0;
    static const char names[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char *p = strstr(names, month);
    if (!p || strlen(month) != 3 || (p - names) % 3) return 0;
    const int mon = (int)(p - names) / 3 + 1;
    // The server remembers the largest time it has seen: a wrong date far in the future would lock us out.
    if (year < 2026 || year > 2035 || day < 1 || day > 31 || h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s > 60) return 0;
    const int y = mon <= 2 ? year - 1 : year;
    const int yoe = y - 2000, doy = (153 * (mon + (mon > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const int64_t days = yoe * 365LL + yoe / 4 - yoe / 100 + yoe / 400 + doy + 11017;  // since 1970; 2000-03-01 = 11017
    return days * 86400 + h * 3600 + m * 60 + s;
}
