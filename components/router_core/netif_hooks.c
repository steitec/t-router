/* Network interface hooks: byte counting for the uplink and per device.
 *
 * From https://github.com/martin-ger/esp32_ethernet_router (f9d4d3d), main/netif_hooks.c.
 * Changes for t-router: WiFi access point instead of Ethernet as downlink, reduced to the
 * counters, installed in the lwIP task, packets from the uplink side that are addressed directly
 * to the own network are dropped. Kill switch and segment size for the VPN.
 * SPDX-FileCopyrightText: 2026 martin-ger
 * SPDX-License-Identifier: MIT
 */
#include <string.h>
#include "esp_attr.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/prot/ip4.h"
#include "lwip/ip4.h"
#include "portmap.h"
#include "vpn_logic.h"
#include "netif_hooks.h"
#include "esp_netif_net_stack.h"

#define CLIENT_STATS_MAX 10

typedef struct {
    uint8_t mac[6];
    bool used;
    uint64_t bytes_sent;     /* to this client */
    uint64_t bytes_received; /* from this client */
} client_stats_entry_t;

static client_stats_entry_t client_stats[CLIENT_STATS_MAX];
static int next_slot;
static uint64_t sta_bytes_sent, sta_bytes_received;
static uint32_t ap_net; /* network byte order */

static netif_input_fn sta_input, ap_input;
static netif_linkoutput_fn sta_output, ap_output;

static inline IRAM_ATTR client_stats_entry_t *find_client(const uint8_t *mac) {
    for (int i = 0; i < CLIENT_STATS_MAX; i++) {
        if (client_stats[i].used && memcmp(client_stats[i].mac, mac, 6) == 0) return &client_stats[i];
    }
    return NULL;
}

static IRAM_ATTR err_t sta_input_hook(struct pbuf *p, struct netif *netif) {
    if (p && p->len >= 14 + sizeof(struct ip_hdr)) {
        const uint8_t *frame = p->payload;
        if (frame[12] == 0x08 && frame[13] == 0x00) {
            uint32_t dest;
            memcpy(&dest, frame + 14 + 16, 4);
            /* Answers come to the uplink address; only someone bypassing the NAT uses ours. */
            if ((dest & PP_HTONL(0xFFFFFF00)) == ap_net) {
                pbuf_free(p);
                return ERR_OK;
            }
        }
    }
    if (p) sta_bytes_received += p->tot_len;
    return sta_input(p, netif);
}

static IRAM_ATTR err_t sta_output_hook(struct netif *netif, struct pbuf *p) {
    if (p) sta_bytes_sent += p->tot_len;
    return sta_output(netif, p);
}

static IRAM_ATTR err_t ap_input_hook(struct pbuf *p, struct netif *netif) {
    if (p && p->len >= 14) {
        client_stats_entry_t *e = find_client((const uint8_t *)p->payload + 6);
        if (e) e->bytes_received += p->tot_len;
    }
    return ap_input(p, netif);
}

static IRAM_ATTR err_t ap_output_hook(struct netif *netif, struct pbuf *p) {
    if (p && p->len >= 14) {
        client_stats_entry_t *e = find_client(p->payload);
        if (e) e->bytes_sent += p->tot_len;
    }
    return ap_output(netif, p);
}

/* --- VPN ---------------------------------------------------------------------------------------- */
static struct netif *ap_netif;
static struct netif *volatile tunnel;
static volatile uint16_t tunnel_mss;
static volatile bool tunnel_only = true;
static volatile uint32_t up_ip, up_mask, dropped;

void hooks_set_gate(bool only, uint32_t uplink_ip, uint32_t uplink_mask) {
    if (only) tunnel_only = true; /* close first, open last */
    up_ip = uplink_ip;
    up_mask = uplink_mask;
    tunnel_only = only;
}

void hooks_set_tunnel(struct netif *t, uint16_t mss) {
    tunnel_mss = mss;
    tunnel = t;
}

uint32_t hooks_dropped(void) { return dropped; }

/* Is this the answer of a device to a connection that came in through a port forward? */
static bool forward_reply(const struct pbuf *p, const struct ip_hdr *ip) {
    const int hl = IPH_HL_BYTES(ip);
    if ((IPH_OFFSET(ip) & PP_HTONS(IP_OFFMASK)) || hl < 20 || p->len < hl + 2) return false;
    uint16_t port;
    memcpy(&port, (const uint8_t *)ip + hl, 2);
    for (int i = 0; i < PORTMAP_MAX; i++) {
        const struct portmap_table_entry *e = &portmap_tab[i];
        if (e->valid && e->proto == IPH_PROTO(ip) && e->daddr == ip->src.addr && e->dport == lwip_ntohs(port)) return true;
    }
    return false;
}

/* LWIP_HOOK_IP4_INPUT: runs in the same task and right before the routing decision */
IRAM_ATTR int trouter_ip4_input(struct pbuf *p, struct netif *inp) {
    struct netif *t = tunnel;
    if (p->len < sizeof(struct ip_hdr) || (inp != ap_netif && (!t || inp != t))) return 0;
    const struct ip_hdr *ip = p->payload;
    const uint32_t dst = ip->dest.addr;
    if (inp != ap_netif) { /* from the tunnel: nobody there may address our devices directly */
        if ((dst & PP_HTONL(0xFFFFFF00)) == ap_net) goto drop;
        vl_clamp_mss(p->payload, p->len, tunnel_mss);
        return 0;
    }
    const bool own = (dst & PP_HTONL(0xFFFFFF00)) == ap_net;
    if (!own && (tunnel_only || t)) {
        ip4_addr_t s, d;
        ip4_addr_copy(s, ip->src);
        ip4_addr_copy(d, ip->dest);
        const bool via = t && ip4_route_src(&s, &d) == t;
        if (!vl_packet_ok(tunnel_only, via, lwip_ntohl(dst), lwip_ntohl(ap_net), lwip_ntohl(up_ip), lwip_ntohl(up_mask),
                          tunnel_only && !via && forward_reply(p, ip))) goto drop;
        if (via) vl_clamp_mss(p->payload, p->len, tunnel_mss);
    }
    return 0;
drop:
    dropped++;
    pbuf_free(p);
    return 1;
}

static void install(esp_netif_t *handle, netif_input_fn in_hook, netif_linkoutput_fn out_hook, netif_input_fn *in,
                    netif_linkoutput_fn *out) {
    struct netif *n = handle ? esp_netif_get_netif_impl(handle) : NULL;
    if (!n || !n->input || n->input == in_hook) return;
    *in = n->input;
    n->input = in_hook;
    *out = n->linkoutput;
    n->linkoutput = out_hook;
}

static esp_netif_t *handles[2];

static esp_err_t install_in_lwip(void *ctx) {
    (void)ctx;
    ap_netif = handles[1] ? esp_netif_get_netif_impl(handles[1]) : NULL;
    install(handles[0], sta_input_hook, sta_output_hook, &sta_input, &sta_output);
    install(handles[1], ap_input_hook, ap_output_hook, &ap_input, &ap_output);
    return ESP_OK;
}

void hooks_install(esp_netif_t *sta, esp_netif_t *ap) {
    handles[0] = sta;
    handles[1] = ap;
    esp_netif_tcpip_exec(install_in_lwip, NULL);
}

void hooks_set_ap_ip(uint32_t ip) { ap_net = ip & PP_HTONL(0xFFFFFF00); }

void hooks_uplink_bytes(uint64_t *received, uint64_t *sent) {
    *received = sta_bytes_received;
    *sent = sta_bytes_sent;
}

void hooks_client_connected(const uint8_t *mac) {
    if (find_client(mac)) return; /* keep the counters after a reconnect */
    client_stats_entry_t *e = &client_stats[next_slot]; /* oldest entry; there are more than clients */
    next_slot = (next_slot + 1) % CLIENT_STATS_MAX;
    e->used = false;
    memcpy(e->mac, mac, 6);
    e->bytes_sent = e->bytes_received = 0;
    e->used = true;
}

void hooks_client_bytes(const uint8_t *mac, uint64_t *to_client, uint64_t *from_client) {
    const client_stats_entry_t *e = find_client(mac);
    *to_client = e ? e->bytes_sent : 0;
    *from_client = e ? e->bytes_received : 0;
}
