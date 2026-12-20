#include <stdio.h>
#include <string.h>

#include "vpn_logic.h"
#include "vpn_profile.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)
#define IP(a, b, c, d) (((uint32_t)(a) << 24) | ((b) << 16) | ((c) << 8) | (d))

static void gate(void) {
    for (int i = 0; i < 32; i++) {  // every combination
        const vl_input_t in = {i & 1, i & 2, i & 4, i & 8, i & 16};
        const bool only = vl_tunnel_only(&in), want = vl_want_tunnel(&in);
        if (!in.on) CHECK(!only && !want);
        if (in.on && in.lock && !in.uplink_up) CHECK(only);  // before and between networks
        if (in.on && in.lock && in.uplink_up) CHECK(only == !(in.trusted || in.login));
        if (!in.lock) CHECK(!only);
        if (want) CHECK(in.on && in.uplink_up && !in.trusted && !in.login);
    }
}

static void packets(void) {
    const uint32_t ap = IP(192, 168, 4, 1), up = IP(10, 1, 2, 3), m = 0xFFFFFF00, web = IP(93, 184, 216, 34);
    CHECK(vl_packet_ok(false, false, web, ap, up, m, false));
    CHECK(vl_packet_ok(true, true, web, ap, up, m, false));
    CHECK(!vl_packet_ok(true, false, web, ap, up, m, false));
    CHECK(!vl_packet_ok(true, false, web, ap, up, m, true));
    CHECK(vl_packet_ok(true, false, ap, ap, up, m, false));
    CHECK(vl_packet_ok(true, false, IP(192, 168, 4, 77), ap, up, m, false));
    CHECK(!vl_packet_ok(true, false, IP(192, 168, 5, 1), ap, up, m, false));
    CHECK(vl_packet_ok(true, false, 0xFFFFFFFF, ap, up, m, false));
    CHECK(!vl_packet_ok(true, false, IP(10, 1, 2, 9), ap, up, m, false));
    CHECK(vl_packet_ok(true, false, IP(10, 1, 2, 9), ap, up, m, true));
    CHECK(!vl_packet_ok(true, false, IP(10, 1, 3, 9), ap, up, m, true));
    CHECK(!vl_packet_ok(true, false, web, ap, IP(93, 184, 216, 1), m, true));  // public "local" network
    CHECK(!vl_packet_ok(true, false, web, ap, 0, 0, true));
}

static uint16_t sum(const uint8_t *ip, size_t len) {  // TCP checksum over everything, 0 = correct
    uint32_t s = 6 + (uint32_t)len - 20;
    for (int i = 12; i < 20; i += 2) s += (uint32_t)(ip[i] << 8 | ip[i + 1]);
    for (size_t i = 20; i < len; i += 2) s += (uint32_t)(ip[i] << 8 | (i + 1 < len ? ip[i + 1] : 0));
    while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
    return (uint16_t)~s;
}

static void mss(void) {
    for (int odd = 0; odd < 2; odd++) {
        uint8_t p[48] = {0x45, 0, 0, 48, 0, 1, 0x40, 0, 64, 6, 0, 0, 192, 168, 4, 2, 1, 1, 1, 1, 0x12, 0x34, 0, 80};
        p[32] = 0x70;
        p[33] = 2;
        uint8_t *o = p + 40;
        if (odd) *o++ = 1;
        o[0] = 2, o[1] = 4, o[2] = 1460 >> 8, o[3] = 1460 & 255;
        const uint16_t c = sum(p, 48);
        p[36] = c >> 8, p[37] = c & 255;
        CHECK(sum(p, 48) == 0);
        uint8_t before[48];
        memcpy(before, p, 48);
        for (size_t n = 0; n < 48; n++) {  // cut off: untouched
            vl_clamp_mss(p, n, 1240);
            CHECK(!memcmp(p, before, 48));
        }
        vl_clamp_mss(p, 48, 1460);
        CHECK(!memcmp(p, before, 48));
        vl_clamp_mss(p, 48, 1240);
        CHECK((o[2] << 8 | o[3]) == 1240);
        CHECK(sum(p, 48) == 0);
        memcpy(p, before, 48);
        p[33] = 0x10;  // no SYN
        vl_clamp_mss(p, 48, 1240);
        CHECK((o[2] << 8 | o[3]) == 1460);
        memcpy(p, before, 48);
        o[1] = 0;  // broken option must not loop
        vl_clamp_mss(p, 48, 1240);
        CHECK((o[2] << 8 | o[3]) == 1460);
    }
}

static void private_mac(void) {
    for (int i = 0; i < 256; i++) {
        const uint8_t h[6] = {(uint8_t)i, 1, 2, 3, 4, 5};
        uint8_t m[6];
        vl_private_mac(h, m);
        CHECK((m[0] & 3) == 2 && (m[0] & 0xFC) == (i & 0xFC) && !memcmp(m + 1, h + 1, 5));
    }
}

static void probe(void) {
    CHECK(vl_probe(-1) == PROBE_NO_ANSWER && vl_probe(0) == PROBE_NO_ANSWER);
    CHECK(vl_probe(204) == PROBE_INTERNET);
    CHECK(vl_probe(200) == PROBE_LOGIN && vl_probe(302) == PROBE_LOGIN && vl_probe(511) == PROBE_LOGIN);
    CHECK(vl_http_date("Sun, 20 Dec 2026 12:00:00 GMT") == 1797768000);
    CHECK(vl_http_date("Tue, 29 Feb 2028 23:59:59 GMT") == 1835481599);
    CHECK(vl_http_date("Mon, 01 Mar 2027 00:00:00 GMT") == 1803859200);
    CHECK(!vl_http_date(NULL) && !vl_http_date("") && !vl_http_date("Sun, 20 Xxx 2026 12:00:00 GMT"));
    CHECK(!vl_http_date("Sun, 20 anF 2026 12:00:00 GMT"));
    CHECK(!vl_http_date("Sun, 20 Dec 2099 12:00:00 GMT") && !vl_http_date("Sun, 20 Dec 1999 12:00:00 GMT"));
}

#define K1 "AQIDBAUGBwgJCgsMDQ4PEBESExQVFhcYGRobHB0eHyA="
#define K2 "//////////////////////////////////////////8="
#define GOOD "[Interface]\nPrivateKey = " K1 "\nAddress = fd00::2/128, 10.2.0.2/32\nDNS = 10.2.0.1\n\n[Peer]\n# server\n" \
             "PublicKey = " K2 "\nAllowedIPs = 0.0.0.0/0, ::/0\nEndpoint = vpn.example.org:51820\n"

static void replaced(const char *from, const char *to, bool good) {
    char t[1200];
    vpn_profile_t p;
    const char *at = strstr(GOOD, from);
    CHECK(at != NULL);
    snprintf(t, sizeof(t), "%.*s%s%s", (int)(at - GOOD), GOOD, to, at + strlen(from));
    const char *err = vp_parse_conf(t, &p);
    if (!err != good) printf("\"%s\" -> \"%s\": %s\n", from, to, err ? err : "accepted"), failed++;
}

static void conf(void) {
    uint8_t key[32];
    char text[45];
    CHECK(vp_key_decode(K1, key) && key[0] == 1 && key[31] == 32);
    vp_key_encode(key, text);
    CHECK(!strcmp(text, K1));
    CHECK(!vp_key_decode("", key) && !vp_key_decode("AQID", key));
    vpn_profile_t p;
    CHECK(!vp_parse_conf(GOOD, &p));
    CHECK(p.ip == IP(10, 2, 0, 2) && p.dns == IP(10, 2, 0, 1) && p.ports[0] == 51820 && !p.ports[1]);
    CHECK(!strcmp(p.host, "vpn.example.org") && p.peer_key[0] == 0xFF && p.mtu == 1420 && !p.has_preshared && vp_valid(&p));
    CHECK(vp_parse_conf("", &p) && vp_parse_conf("hello", &p) && vp_parse_conf("[Interface]\n", &p));
    replaced("\nDNS = 10.2.0.1", "", true);
    replaced("DNS = 10.2.0.1", "dns=10.2.0.1\r", true);
    replaced("DNS = 10.2.0.1", "MTU = 1280", true);
    replaced("DNS = 10.2.0.1", "MTU = 99", false);
    replaced("DNS = 10.2.0.1", "PostUp = something", true);
    replaced("fd00::2/128, 10.2.0.2/32", "fd00::2/128", false);
    replaced("PrivateKey = AQ", "PrivateKey = A", false);
    replaced("PublicKey = //", "PublicKey = !/", false);
    replaced("0.0.0.0/0, ::/0", "10.0.0.0/8", false);
    replaced("0.0.0.0/0, ::/0", "10.0.0.0/0", false);
    replaced("0.0.0.0/0, ::/0", "::/0,0.0.0.0/0", true);
    replaced("vpn.example.org:51820", "vpn.example.org", false);
    replaced("vpn.example.org:51820", "vpn.example.org:0", false);
    replaced("vpn.example.org:51820", "[2001:db8::1]:51820", false);
    replaced("vpn.example.org:51820", ":51820", false);
    replaced("# server", "PresharedKey = " K1, true);
    replaced("# server", "PresharedKey = abc", false);
    replaced("# server", "PublicKey = " K1 "\n[Peer]", false);
    for (size_t n = 0; n < strlen(GOOD); n++) {  // cut off anywhere: never a crash, never an invalid profile
        char t[1200];
        snprintf(t, sizeof(t), "%.*s", (int)n, GOOD);
        if (!vp_parse_conf(t, &p)) CHECK(vp_valid(&p));
    }
}

int main(void) {
    conf();
    gate();
    packets();
    mss();
    probe();
    private_mac();
    if (!failed) puts("ok");
    return failed != 0;
}
