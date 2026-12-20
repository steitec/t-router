#include "tunnel.h"

#include <esp_netif.h>
#include <esp_random.h>
#include <lwip/ip.h>
#include <lwip/netif.h>
#include <string.h>

#include "crypto.h"
#include "wireguard-platform.h"
#include "wireguardif.h"

static struct netif wg;
static bool is_open;
static uint8_t peer;

// ESP-IDF's callbacks take netif->state for an esp_netif_t: hide the library's data while they run.
#define HIDDEN(code) do { void *state = wg.state; wg.state = NULL; code; wg.state = state; } while (0)

static esp_err_t open_in_lwip(void *ctx) {
    const vpn_profile_t *p = ctx;
    char private_key[45], peer_key[45];
    vp_key_encode(p->private_key, private_key);
    vp_key_encode(p->peer_key, peer_key);
    struct wireguardif_init_data d = {.private_key = private_key, .netif_key = "WIFI_STA_DEF", .max_peers = 1};
    memcpy(wireguardif_reserved, p->reserved, 3);
    memset(&wg, 0, sizeof(wg));
    const bool added = netif_add(&wg, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4, &d, wireguardif_init, ip_input) != NULL;
    memset(private_key, 0, sizeof(private_key));
    if (!added) return ESP_FAIL;
    wg.mtu = p->mtu;
    const ip4_addr_t ip = {.addr = lwip_htonl(p->ip)}, mask = {.addr = 0xFFFFFFFF};
    HIDDEN(netif_set_addr(&wg, &ip, &mask, IP4_ADDR_ANY4); netif_set_up(&wg));
    struct wireguardif_peer w;
    wireguardif_peer_init(&w);
    w.public_key = peer_key;
    w.preshared_key = p->has_preshared ? p->preshared_key : NULL;
    w.keep_alive = p->keepalive;
    w.allowed_ip = *IP_ADDR_ANY;
    w.allowed_mask = *IP_ADDR_ANY;
    is_open = true;
    return wireguardif_add_peer(&wg, &w, &peer) == ERR_OK ? ESP_OK : ESP_FAIL;
}

static esp_err_t close_in_lwip(void *ctx) {
    wireguardif_shutdown(&wg);
    HIDDEN(netif_remove(&wg));
    wireguardif_fini(&wg);
    is_open = false;
    return ESP_OK;
}

typedef struct { ip_addr_t ip; uint16_t port; } target_t;
static esp_err_t connect_in_lwip(void *ctx) {
    const target_t *t = ctx;
    wireguardif_disconnect(&wg, peer);
    wireguardif_update_endpoint(&wg, peer, &t->ip, t->port);
    return wireguardif_connect(&wg, peer) == ERR_OK ? ESP_OK : ESP_FAIL;
}

static esp_err_t up_in_lwip(void *ctx) {
    return wireguardif_peer_is_up(&wg, peer, NULL, NULL) == ERR_OK && !wireguardif_peer_stalled(&wg, peer) ? ESP_OK : ESP_FAIL;
}

bool tunnel_open(const vpn_profile_t *p) {
    static bool ready;
    if (!ready) ready = wireguard_platform_init() == ESP_OK;
    if (!ready) return false;
    tunnel_close();
    if (esp_netif_tcpip_exec(open_in_lwip, (void *)p) == ESP_OK) return true;
    tunnel_close();
    return false;
}

void tunnel_close(void) {
    if (is_open) esp_netif_tcpip_exec(close_in_lwip, NULL);
}

void tunnel_connect(uint32_t server, uint16_t port) {
    target_t t = {.port = port};
    ip_addr_set_ip4_u32(&t.ip, lwip_htonl(server));
    if (is_open) esp_netif_tcpip_exec(connect_in_lwip, &t);
}

bool tunnel_up(void) { return is_open && esp_netif_tcpip_exec(up_in_lwip, NULL) == ESP_OK; }
struct netif *tunnel_netif(void) { return is_open ? &wg : NULL; }

void tunnel_make_keys(uint8_t private_key[32], uint8_t public_key[32]) {
    static const uint8_t base[32] = {9};
    esp_fill_random(private_key, 32);
    private_key[0] &= 248;
    private_key[31] = (private_key[31] & 127) | 64;
    wireguard_x25519(public_key, private_key, base);
}
