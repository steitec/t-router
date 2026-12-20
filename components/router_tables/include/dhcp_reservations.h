/* DHCP reservations and lease queries.
 *
 * From https://github.com/martin-ger/esp32_ethernet_router (f9d4d3d), reduced for t-router.
 * SPDX-FileCopyrightText: 2026 martin-ger
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MAX_DHCP_RESERVATIONS 10
#define DHCP_RESERVATION_NAME_LEN 32

/* IP addresses in network byte order */
struct dhcp_reservation_entry {
    uint8_t mac[6];
    uint32_t ip;
    char name[DHCP_RESERVATION_NAME_LEN];
    uint8_t valid;
};

typedef struct {
    uint8_t mac[6];
    uint32_t ip;
    uint32_t lease_timer;
    char hostname[DHCP_RESERVATION_NAME_LEN]; /* from DHCP option 12 */
} dhcp_lease_info_t;

extern struct dhcp_reservation_entry dhcp_reservations[MAX_DHCP_RESERVATIONS];

void load_dhcp_reservations(void);
/* ESP_ERR_INVALID_STATE: the address belongs to another device; ESP_ERR_NO_MEM: table full */
esp_err_t add_dhcp_reservation(const uint8_t *mac, uint32_t ip, const char *name);
esp_err_t del_dhcp_reservation(const uint8_t *mac);
/* Move all reservations into the /24 of new_ap_ip (host byte order) */
esp_err_t move_dhcp_reservations(uint32_t new_ap_ip);
uint32_t lookup_dhcp_reservation(const uint8_t *mac);
bool is_ip_reserved_for_other(uint32_t ip, const uint8_t *mac);

/* Implemented by the dhcpserver component; call it in the lwIP task */
int dhcps_get_active_leases(dhcp_lease_info_t *leases, int max_leases);

#ifdef __cplusplus
}
#endif
