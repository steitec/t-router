/* DHCP reservation management.
 *
 * From https://github.com/martin-ger/esp32_ethernet_router (f9d4d3d), main/dhcp_manager.c.
 * Changes for t-router: storage through the settings component, no console output and LAN
 * isolation, duplicate addresses are rejected, move to another subnet.
 * SPDX-FileCopyrightText: 2026 martin-ger
 * SPDX-License-Identifier: MIT
 */
#include <string.h>
#include "lwip/def.h"
#include "router_logic.h"
#include "settings.h"
#include "dhcp_reservations.h"

struct dhcp_reservation_entry dhcp_reservations[MAX_DHCP_RESERVATIONS];

static esp_err_t save(void) {
    return settings_save_blob("dhcp_res", dhcp_reservations, sizeof(dhcp_reservations));
}

void load_dhcp_reservations(void) {
    if (settings_load_blob("dhcp_res", dhcp_reservations, sizeof(dhcp_reservations)) != ESP_OK) {
        memset(dhcp_reservations, 0, sizeof(dhcp_reservations));
    }
    for (int i = 0; i < MAX_DHCP_RESERVATIONS; i++) {
        dhcp_reservations[i].name[DHCP_RESERVATION_NAME_LEN - 1] = '\0';
    }
}

esp_err_t add_dhcp_reservation(const uint8_t *mac, uint32_t ip, const char *name) {
    if (is_ip_reserved_for_other(ip, mac)) {
        return ESP_ERR_INVALID_STATE;
    }
    struct dhcp_reservation_entry *e = NULL;
    for (int i = 0; i < MAX_DHCP_RESERVATIONS && !e; i++) {
        if (dhcp_reservations[i].valid && memcmp(dhcp_reservations[i].mac, mac, 6) == 0) {
            e = &dhcp_reservations[i];
        }
    }
    for (int i = 0; i < MAX_DHCP_RESERVATIONS && !e; i++) {
        if (!dhcp_reservations[i].valid) {
            e = &dhcp_reservations[i];
        }
    }
    if (!e) {
        return ESP_ERR_NO_MEM;
    }
    memcpy(e->mac, mac, 6);
    e->ip = ip;
    strlcpy(e->name, name ? name : "", sizeof(e->name));
    e->valid = 1;
    return save();
}

esp_err_t del_dhcp_reservation(const uint8_t *mac) {
    for (int i = 0; i < MAX_DHCP_RESERVATIONS; i++) {
        if (dhcp_reservations[i].valid && memcmp(dhcp_reservations[i].mac, mac, 6) == 0) {
            dhcp_reservations[i].valid = 0;
            return save();
        }
    }
    return ESP_OK;
}

esp_err_t move_dhcp_reservations(uint32_t new_ap_ip) {
    bool any = false;
    for (int i = 0; i < MAX_DHCP_RESERVATIONS; i++) {
        if (dhcp_reservations[i].valid) {
            dhcp_reservations[i].ip = htonl(rl_move_ip(ntohl(dhcp_reservations[i].ip), new_ap_ip));
            any = true;
        }
    }
    return any ? save() : ESP_OK;
}

uint32_t lookup_dhcp_reservation(const uint8_t *mac) {
    for (int i = 0; i < MAX_DHCP_RESERVATIONS; i++) {
        if (dhcp_reservations[i].valid && memcmp(dhcp_reservations[i].mac, mac, 6) == 0) {
            return dhcp_reservations[i].ip;
        }
    }
    return 0;
}

bool is_ip_reserved_for_other(uint32_t ip, const uint8_t *mac) {
    if (ip == 0) return false;
    for (int i = 0; i < MAX_DHCP_RESERVATIONS; i++) {
        if (dhcp_reservations[i].valid && dhcp_reservations[i].ip == ip &&
            memcmp(dhcp_reservations[i].mac, mac, 6) != 0) {
            return true;
        }
    }
    return false;
}
