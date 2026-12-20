#include "vpn_profile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "router_logic.h"

static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

bool vp_key_decode(const char *t, uint8_t out[32]) {
    if (strlen(t) != 44 || t[43] != '=') return false;
    uint32_t v = 0;
    int bits = 0, n = 0;
    uint8_t key[32];
    for (int i = 0; i < 43; i++) {
        const char *p = strchr(b64, t[i]);
        if (!p) return false;
        v = v << 6 | (uint32_t)(p - b64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            key[n++] = (uint8_t)(v >> bits);
        }
    }
    if (n != 32 || (v & 3)) return false;
    memcpy(out, key, 32);
    return true;
}

void vp_key_encode(const uint8_t key[32], char out[45]) {
    for (int i = 0, o = 0; i < 32; i += 3) {
        const uint32_t v = (uint32_t)key[i] << 16 | (i + 1 < 32 ? key[i + 1] << 8 : 0) | (i + 2 < 32 ? key[i + 2] : 0);
        for (int k = 18; k >= 0; k -= 6) out[o++] = b64[v >> k & 63];
    }
    out[43] = '=';
    out[44] = 0;
}

static bool zero(const uint8_t *k) {
    uint8_t x = 0;
    for (int i = 0; i < 32; i++) x |= k[i];
    return !x;
}

bool vp_valid(const vpn_profile_t *p) {
    return p->version == VP_VERSION && !zero(p->private_key) && !zero(p->peer_key) && p->ip && p->dns && p->host[0] &&
           memchr(p->host, 0, sizeof(p->host)) && memchr(p->name, 0, sizeof(p->name)) && p->ports[0] && p->mtu >= 576 &&
           p->mtu <= 1500;
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    size_t n = strlen(s);
    while (n && strchr(" \t\r\n", s[n - 1])) s[--n] = 0;
    return s;
}

// First IPv4 address of a list like "10.2.0.2/32, fd00::2/128"
static uint32_t first_ip(const char *list) {
    while (*list) {
        char part[64];
        const size_t n = strcspn(list, ",");
        uint32_t ip;
        if (n < sizeof(part)) {
            memcpy(part, list, n);
            part[n] = 0;
            char *t = trim(part);
            t[strcspn(t, "/")] = 0;
            if (rl_parse_ip(t, &ip)) return ip;
        }
        list += n + (list[n] == ',');
    }
    return 0;
}

static bool same(const char *a, const char *b) {
    for (; *a && *b; a++, b++)
        if ((*a | 32) != (*b | 32)) return false;
    return *a == *b;
}

static bool has_default_route(const char *list) {
    const char *p = strstr(list, "0.0.0.0/0");
    return p && (p == list || strchr(" ,\t", p[-1])) && (!p[9] || strchr(" ,\t", p[9]));
}

static const char *parse(char *copy, vpn_profile_t *p) {
    enum { NONE, IFACE, PEER } section = NONE;
    int peers = 0;
    bool all = false;
    for (char *save, *l = strtok_r(copy, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
        l[strcspn(l, "#")] = 0;
        l = trim(l);
        if (!*l) continue;
        if (*l == '[') {
            section = same(l, "[Interface]") ? IFACE : same(l, "[Peer]") ? PEER : NONE;
            if (section == NONE) return "Unknown section in the file";
            if (section == PEER && ++peers > 1) return "Only files with one [Peer] are supported";
            continue;
        }
        char *v = strchr(l, '=');
        if (!v || section == NONE) return "This is not a WireGuard file";
        *v++ = 0;
        const char *k = trim(l);
        v = trim(v);
        if (section == IFACE) {
            if (same(k, "PrivateKey")) {
                if (!vp_key_decode(v, p->private_key)) return "PrivateKey is damaged";
            } else if (same(k, "Address")) {
                if (!p->ip) p->ip = first_ip(v);
            } else if (same(k, "DNS")) {
                if (!p->dns) p->dns = first_ip(v);
            } else if (same(k, "MTU")) {
                const int m = atoi(v);
                if (m < 576 || m > 1500) return "MTU must be 576 to 1500";
                p->mtu = (uint16_t)(m < 1420 ? m : 1420);
            }
        } else {
            if (same(k, "PublicKey")) {
                if (!vp_key_decode(v, p->peer_key)) return "PublicKey is damaged";
            } else if (same(k, "PresharedKey")) {
                if (!vp_key_decode(v, p->preshared_key)) return "PresharedKey is damaged";
                p->has_preshared = true;
            } else if (same(k, "AllowedIPs")) {
                all |= has_default_route(v);
            } else if (same(k, "PersistentKeepalive")) {
                const int s = atoi(v);
                p->keepalive = (uint16_t)(s > 0 && s <= 3600 ? s : 0);
            } else if (same(k, "Endpoint")) {
                char *c = strrchr(v, ':');
                if (*v == '[') return "The server has only an IPv6 address";
                if (!c || !rl_parse_port(c + 1, &p->ports[0])) return "Endpoint needs server:port";
                *c = 0;
                if (!*v || strlen(v) >= sizeof(p->host)) return "Endpoint: the server name is too long";
                strcpy(p->host, v);
            }
        }
    }
    if (!peers) return "This is not a WireGuard file";
    if (zero(p->private_key)) return "PrivateKey is missing";
    if (zero(p->peer_key)) return "PublicKey is missing";
    if (!p->ip) return "An IPv4 Address is missing";
    if (!p->host[0]) return "Endpoint is missing";
    if (!all) return "AllowedIPs must contain 0.0.0.0/0";  // else part of the traffic would stay blocked
    return NULL;
}

const char *vp_parse_conf(const char *text, vpn_profile_t *out) {
    vpn_profile_t p = {.version = VP_VERSION, .mtu = 1420, .keepalive = 25};
    char *copy = strdup(text);
    if (!copy) return "Not enough memory";
    const char *err = parse(copy, &p);
    memset(copy, 0, strlen(text));
    free(copy);
    if (err) return err;
    if (!p.dns) p.dns = 0x01010101;
    snprintf(p.name, sizeof(p.name), "%.31s", p.host);
    if (!vp_valid(&p)) return "This file cannot be used";
    *out = p;
    return NULL;
}
