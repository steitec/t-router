#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>

#include "dhcp_reservations.h"
#include "lwip/lwip_napt.h"
#include "portmap.h"
#include "settings.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)
#define IP(a, b, c, d) htonl(((uint32_t)(a) << 24) | ((b) << 16) | ((c) << 8) | (d))

// --- NVS ---
static unsigned char store[2][2048];
static size_t stored[2];
static esp_err_t store_result;
static int slot(const char *key) { return !strcmp(key, "portmap"); }
esp_err_t settings_save_blob(const char *key, const void *d, size_t n) {
    if (store_result) return store_result;
    memcpy(store[slot(key)], d, n);
    stored[slot(key)] = n;
    return ESP_OK;
}
esp_err_t settings_load_blob(const char *key, void *d, size_t n) {
    if (stored[slot(key)] != n) return ESP_FAIL;
    memcpy(d, store[slot(key)], n);
    return ESP_OK;
}

// --- NAT like lwIP, including the second entry it adds for a port that is already there ---
static struct { int valid; uint8_t proto; uint32_t maddr, daddr; uint16_t mport, dport; } nat[IP_PORTMAP_MAX];
uint8_t ip_portmap_add(uint8_t proto, uint32_t maddr, uint16_t mport, uint32_t daddr, uint16_t dport) {
    for (int i = 0; i < IP_PORTMAP_MAX; i++) {
        if (nat[i].valid) continue;
        nat[i].valid = 1;
        nat[i].proto = proto;
        nat[i].maddr = maddr;
        nat[i].mport = mport;
        nat[i].daddr = daddr;
        nat[i].dport = dport;
        return 1;
    }
    return 0;
}
uint8_t ip_portmap_remove(uint8_t proto, uint16_t mport) {
    for (int i = 0; i < IP_PORTMAP_MAX; i++)
        if (nat[i].valid && nat[i].proto == proto && nat[i].mport == mport) {
            nat[i].valid = 0;
            return 1;
        }
    return 0;
}
static int nat_count(uint32_t maddr) {
    int n = 0;
    for (int i = 0; i < IP_PORTMAP_MAX; i++) n += nat[i].valid && (!maddr || nat[i].maddr == maddr);
    return n;
}

static void reservations(void) {
    uint8_t a[6] = {1, 2, 3, 4, 5, 6}, b[6] = {1, 2, 3, 4, 5, 7};
    load_dhcp_reservations();
    CHECK(add_dhcp_reservation(a, IP(192, 168, 4, 10), "raspi") == ESP_OK);
    CHECK(add_dhcp_reservation(b, IP(192, 168, 4, 10), "other") == ESP_ERR_INVALID_STATE);
    CHECK(lookup_dhcp_reservation(a) == IP(192, 168, 4, 10));
    CHECK(lookup_dhcp_reservation(b) == 0);
    CHECK(is_ip_reserved_for_other(IP(192, 168, 4, 10), b));
    CHECK(!is_ip_reserved_for_other(IP(192, 168, 4, 10), a));
    CHECK(add_dhcp_reservation(a, IP(192, 168, 4, 11), "a name that is much longer than the field can hold") == ESP_OK);
    CHECK(strlen(dhcp_reservations[0].name) == DHCP_RESERVATION_NAME_LEN - 1);
    CHECK(move_dhcp_reservations(ntohl(IP(192, 168, 44, 1))) == ESP_OK);
    memset(dhcp_reservations, 0, sizeof(dhcp_reservations));
    load_dhcp_reservations();  // after a restart
    CHECK(lookup_dhcp_reservation(a) == IP(192, 168, 44, 11));
    for (int i = 1; i < MAX_DHCP_RESERVATIONS; i++) {
        b[0] = (uint8_t)(10 + i);
        CHECK(add_dhcp_reservation(b, IP(192, 168, 44, 20 + i), NULL) == ESP_OK);
    }
    b[0] = 99;
    CHECK(add_dhcp_reservation(b, IP(192, 168, 44, 99), NULL) == ESP_ERR_NO_MEM);
    CHECK(del_dhcp_reservation(a) == ESP_OK);
    CHECK(lookup_dhcp_reservation(a) == 0);
    stored[0] = 17;  // damaged
    load_dhcp_reservations();
    CHECK(!dhcp_reservations[1].valid);
}

static void forwards(void) {
    const uint32_t up1 = IP(10, 0, 0, 5), up2 = IP(10, 0, 0, 6), t = IP(192, 168, 4, 10);
    load_portmap_tab();
    CHECK(add_portmap(PROTO_TCP, 8080, t, 80) == ESP_OK);
    CHECK(nat_count(0) == 0);  // no uplink yet
    apply_portmap_tab(up1);
    CHECK(nat_count(up1) == 1);
    apply_portmap_tab(up1);
    CHECK(nat_count(0) == 1);  // no duplicates
    CHECK(add_portmap(PROTO_UDP, 8080, t, 53) == ESP_OK);
    CHECK(add_portmap(PROTO_TCP, 8080, t, 81) == ESP_OK);  // replaces
    CHECK(nat_count(up1) == 2);
    apply_portmap_tab(up2);  // new uplink address
    CHECK(nat_count(up2) == 2 && nat_count(0) == 2);
    CHECK(move_portmaps(ntohl(IP(10, 44, 0, 1))) == ESP_OK);
    CHECK(nat_count(up2) == 2 && portmap_tab[0].daddr == IP(10, 44, 0, 10));
    for (int i = 0; i < IP_PORTMAP_MAX; i++) CHECK(!nat[i].valid || nat[i].daddr == IP(10, 44, 0, 10));
    memset(portmap_tab, 0, sizeof(portmap_tab));
    load_portmap_tab();
    CHECK(portmap_tab[0].valid && portmap_tab[0].dport == 81);
    CHECK(del_portmap(PROTO_TCP, 8080) == ESP_OK);
    CHECK(nat_count(0) == 1);
    CHECK(del_portmaps_to(IP(10, 44, 0, 10)) == ESP_OK);
    CHECK(nat_count(0) == 0);
    for (int i = 0; i < PORTMAP_MAX; i++) CHECK(add_portmap(PROTO_TCP, (uint16_t)(1000 + i), t, 80) == ESP_OK);
    CHECK(add_portmap(PROTO_TCP, 5000, t, 80) == ESP_ERR_NO_MEM);
    CHECK(nat_count(up2) == PORTMAP_MAX);
    apply_portmap_tab(0);
    CHECK(nat_count(0) == 0);
    store_result = ESP_FAIL;  // NVS full: reported, still works until the restart
    CHECK(del_portmap(PROTO_TCP, 1000) == ESP_FAIL);
    CHECK(!portmap_tab[0].valid);
}

int main(void) {
    reservations();
    forwards();
    printf(failed ? "%d checks failed\n" : "all checks passed\n", failed);
    return failed != 0;
}
