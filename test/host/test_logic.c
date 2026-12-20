// Host tests: cmake -S test/host -B build-host && cmake --build build-host && ctest --test-dir build-host
#include <stdio.h>
#include <string.h>

#include "router_logic.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)
#define CHECK_STR(a, b) do { if (strcmp(a, b)) { printf("%s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, a, b); failed++; } } while (0)
#define IP(a, b, c, d) (((uint32_t)(a) << 24) | ((b) << 16) | ((c) << 8) | (d))

static void credentials(void) {
    char s[80];
    CHECK(!rl_valid_ssid(""));
    CHECK(!rl_valid_ssid(NULL));
    memset(s, 'a', sizeof(s));
    s[32] = 0;
    CHECK(rl_valid_ssid(s));
    s[32] = 'a';
    s[33] = 0;
    CHECK(!rl_valid_ssid(s));
    CHECK(!rl_valid_psk(""));
    CHECK(!rl_valid_psk("1234567"));
    CHECK(rl_valid_psk("12345678"));
    CHECK(!rl_valid_psk("1234567\x01"));
    CHECK(!rl_valid_psk("passw\xc3\xb6rter"));
    memset(s, 'a', sizeof(s));
    s[63] = 0;
    CHECK(rl_valid_psk(s));
    s[63] = 'a';
    s[64] = 0;
    CHECK(!rl_valid_psk(s));

    uint8_t rnd[RL_PSK_LEN];
    char psk[RL_PSK_LEN + 1];
    for (int v = 0; v < 256; v++) {
        memset(rnd, v, sizeof(rnd));
        rl_make_psk(psk, rnd);
        CHECK(rl_valid_psk(psk) && strlen(psk) == RL_PSK_LEN);
        CHECK(!strpbrk(psk, "0O1lI"));
    }
}

static void addresses(void) {
    uint32_t ip = 0;
    CHECK(rl_parse_ip("192.168.4.1", &ip) && ip == IP(192, 168, 4, 1));
    CHECK(!rl_parse_ip("192.168.4", &ip));
    CHECK(!rl_parse_ip("192.168.4.256", &ip));
    CHECK(!rl_parse_ip("192.168.4.1x", &ip));
    CHECK(!rl_parse_ip("192.168.4.1.2", &ip));
    CHECK(!rl_parse_ip("192..4.1", &ip));
    CHECK(!rl_parse_ip("-1.2.3.4", &ip));
    CHECK(!rl_parse_ip("", &ip));
    char s[16];
    rl_format_ip(IP(255, 255, 255, 255), s);
    CHECK_STR(s, "255.255.255.255");
    uint16_t p = 0;
    CHECK(rl_parse_port("1", &p) && p == 1);
    CHECK(rl_parse_port("65535", &p) && p == 65535);
    CHECK(!rl_parse_port("0", &p));
    CHECK(!rl_parse_port("65536", &p));
    CHECK(!rl_parse_port("80a", &p));
    CHECK(!rl_parse_port("", &p));
    CHECK(!rl_parse_port("4294967376", &p));
    CHECK(rl_valid_netmask(IP(255, 255, 255, 0)));
    CHECK(rl_valid_netmask(IP(255, 255, 240, 0)));
    CHECK(!rl_valid_netmask(IP(255, 0, 255, 0)));
    CHECK(!rl_valid_netmask(0));
    CHECK(rl_valid_ap_ip(IP(192, 168, 4, 1)));
    CHECK(rl_valid_ap_ip(IP(172, 31, 0, 9)));
    CHECK(!rl_valid_ap_ip(IP(172, 32, 0, 9)));
    CHECK(!rl_valid_ap_ip(IP(8, 8, 8, 8)));
    CHECK(!rl_valid_ap_ip(IP(10, 0, 0, 0)));
    CHECK(!rl_valid_ap_ip(IP(10, 0, 0, 255)));
}

static void subnets(void) {
    const uint32_t m24 = IP(255, 255, 255, 0), m8 = IP(255, 0, 0, 0), m16 = IP(255, 255, 0, 0);
    const uint32_t a = IP(192, 168, 4, 1), b = IP(192, 168, 44, 1), c = IP(10, 44, 0, 1);
    CHECK(rl_subnets_overlap(IP(192, 168, 4, 77), m24, a, m24));
    CHECK(!rl_subnets_overlap(IP(192, 168, 5, 77), m24, a, m24));
    CHECK(rl_subnets_overlap(IP(10, 1, 2, 3), m8, c, m24));
    CHECK(rl_pick_ap_ip(IP(192, 168, 178, 20), m24, a) == a);
    CHECK(rl_pick_ap_ip(IP(192, 168, 4, 20), m24, a) == b);
    CHECK(rl_pick_ap_ip(IP(192, 168, 9, 9), m16, a) == c);
    CHECK(rl_pick_ap_ip(IP(10, 0, 0, 9), m8, c) == a);
    CHECK(rl_pick_ap_ip(IP(192, 168, 1, 9), m24, IP(192, 168, 77, 5)) == IP(192, 168, 77, 5));
    CHECK(rl_move_ip(IP(192, 168, 4, 10), b) == IP(192, 168, 44, 10));
    CHECK(rl_reservation_ok(IP(192, 168, 4, 10), a));
    CHECK(!rl_reservation_ok(a, a));
    CHECK(!rl_reservation_ok(IP(192, 168, 4, 0), a));
    CHECK(!rl_reservation_ok(IP(192, 168, 4, 255), a));
    CHECK(!rl_reservation_ok(IP(192, 168, 5, 10), a));
}

static void qr(void) {
    char s[160];
    CHECK(rl_wifi_qr_text(s, sizeof(s), "T-Deck", "abcd1234", false) > 0);
    CHECK_STR(s, "WIFI:T:WPA;S:T-Deck;P:abcd1234;;");
    rl_wifi_qr_text(s, sizeof(s), "a;b", "p,w:d\"x\\", true);
    CHECK_STR(s, "WIFI:T:WPA;S:a\\;b;P:p\\,w\\:d\\\"x\\\\;H:true;;");
    CHECK(rl_wifi_qr_text(s, 20, "T-Deck", "abcd1234", false) == -1);
}

static void numbers(void) {
    char s[24];
    CHECK(rl_retry_delay_ms(0) == 2000);
    CHECK(rl_retry_delay_ms(1) == 5000);
    CHECK(rl_retry_delay_ms(2) == 10000);
    CHECK(rl_retry_delay_ms(3) == 30000);
    CHECK(rl_retry_delay_ms(4000000000u) == 30000);
    CHECK(rl_rate_bps(1000, 2000, 1000) == 8000);
    CHECK(rl_rate_bps(2000, 1000, 1000) == 0);
    CHECK(rl_rate_bps(0, 1000, 0) == 0);
    rl_format_bytes(999, s, sizeof(s));
    CHECK_STR(s, "999 B");
    rl_format_bytes(1536, s, sizeof(s));
    CHECK_STR(s, "1.5 KB");
    rl_format_bytes(5ull << 30, s, sizeof(s));
    CHECK_STR(s, "5.0 GB");
    rl_format_rate(4200000, s, sizeof(s));
    CHECK_STR(s, "4.2 Mbit/s");
    rl_format_rate(900, s, sizeof(s));
    CHECK_STR(s, "0.9 kbit/s");
}

int main(void) {
    credentials();
    addresses();
    subnets();
    qr();
    numbers();
    printf(failed ? "%d checks failed\n" : "all checks passed\n", failed);
    return failed != 0;
}
