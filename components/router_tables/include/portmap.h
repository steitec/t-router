/* Port forwarding table.
 *
 * From https://github.com/martin-ger/esp32_ethernet_router (f9d4d3d), reduced for t-router.
 * SPDX-FileCopyrightText: 2026 martin-ger
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PORTMAP_MAX 32
#define PROTO_TCP 6
#define PROTO_UDP 17

/* daddr in network byte order, ports in host byte order */
struct portmap_table_entry {
    uint32_t daddr;
    uint16_t mport;
    uint16_t dport;
    uint8_t proto;
    uint8_t valid;
};

extern struct portmap_table_entry portmap_tab[PORTMAP_MAX];

void load_portmap_tab(void);
/* Give all entries to the NAT with the uplink address my_ip (network byte order, 0 = remove all) */
void apply_portmap_tab(uint32_t my_ip);
/* Replaces an entry with the same protocol and outer port */
esp_err_t add_portmap(uint8_t proto, uint16_t mport, uint32_t daddr, uint16_t dport);
esp_err_t del_portmap(uint8_t proto, uint16_t mport);
/* Removes all forwards to this device */
esp_err_t del_portmaps_to(uint32_t daddr);
/* Move all targets into the /24 of new_ap_ip (host byte order) */
esp_err_t move_portmaps(uint32_t new_ap_ip);

#ifdef __cplusplus
}
#endif
