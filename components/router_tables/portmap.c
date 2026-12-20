/* Port mapping (NAPT) table management.
 *
 * From https://github.com/martin-ger/esp32_ethernet_router (f9d4d3d), main/portmap.c.
 * Changes for t-router: storage through the settings component, no VPN and console output, the
 * NAT table is always rebuilt as a whole and only in the lwIP task, move to another subnet.
 * SPDX-FileCopyrightText: 2026 martin-ger
 * SPDX-License-Identifier: MIT
 */
#include <string.h>
#include "esp_netif.h"
#include "lwip/def.h"
#include "lwip/lwip_napt.h"
#include "router_logic.h"
#include "settings.h"
#include "portmap.h"

_Static_assert(PORTMAP_MAX <= IP_PORTMAP_MAX, "more forwards than lwIP supports");

struct portmap_table_entry portmap_tab[PORTMAP_MAX];
static struct portmap_table_entry applied[PORTMAP_MAX]; /* what the NAT knows; lwIP task only */
static uint32_t uplink_ip;

static esp_err_t apply_in_lwip(void *ctx) {
    (void)ctx;
    /* Remove first: ip_portmap_add() would add a second entry for a port that is already there. */
    for (int i = 0; i < PORTMAP_MAX; i++) {
        if (applied[i].valid) {
            ip_portmap_remove(applied[i].proto, applied[i].mport);
        }
    }
    memset(applied, 0, sizeof(applied));
    for (int i = 0; i < PORTMAP_MAX && uplink_ip; i++) {
        const struct portmap_table_entry *e = &portmap_tab[i];
        if (e->valid && ip_portmap_add(e->proto, uplink_ip, e->mport, e->daddr, e->dport)) {
            applied[i] = *e;
        }
    }
    return ESP_OK;
}

void apply_portmap_tab(uint32_t my_ip) {
    uplink_ip = my_ip;
    esp_netif_tcpip_exec(apply_in_lwip, NULL);
}

static esp_err_t save(void) {
    apply_portmap_tab(uplink_ip);
    return settings_save_blob("portmap", portmap_tab, sizeof(portmap_tab));
}

void load_portmap_tab(void) {
    if (settings_load_blob("portmap", portmap_tab, sizeof(portmap_tab)) != ESP_OK) {
        memset(portmap_tab, 0, sizeof(portmap_tab));
    }
}

esp_err_t add_portmap(uint8_t proto, uint16_t mport, uint32_t daddr, uint16_t dport) {
    struct portmap_table_entry *e = NULL;
    for (int i = 0; i < PORTMAP_MAX && !e; i++) {
        if (portmap_tab[i].valid && portmap_tab[i].proto == proto && portmap_tab[i].mport == mport) {
            e = &portmap_tab[i];
        }
    }
    for (int i = 0; i < PORTMAP_MAX && !e; i++) {
        if (!portmap_tab[i].valid) {
            e = &portmap_tab[i];
        }
    }
    if (!e) {
        return ESP_ERR_NO_MEM;
    }
    *e = (struct portmap_table_entry){.daddr = daddr, .mport = mport, .dport = dport, .proto = proto, .valid = 1};
    return save();
}

esp_err_t del_portmap(uint8_t proto, uint16_t mport) {
    for (int i = 0; i < PORTMAP_MAX; i++) {
        if (portmap_tab[i].valid && portmap_tab[i].mport == mport && portmap_tab[i].proto == proto) {
            portmap_tab[i].valid = 0;
            return save();
        }
    }
    return ESP_OK;
}

esp_err_t del_portmaps_to(uint32_t daddr) {
    bool any = false;
    for (int i = 0; i < PORTMAP_MAX; i++) {
        if (portmap_tab[i].valid && portmap_tab[i].daddr == daddr) {
            portmap_tab[i].valid = 0;
            any = true;
        }
    }
    return any ? save() : ESP_OK;
}

esp_err_t move_portmaps(uint32_t new_ap_ip) {
    bool any = false;
    for (int i = 0; i < PORTMAP_MAX; i++) {
        if (portmap_tab[i].valid) {
            portmap_tab[i].daddr = htonl(rl_move_ip(ntohl(portmap_tab[i].daddr), new_ap_ip));
            any = true;
        }
    }
    return any ? save() : ESP_OK;
}
