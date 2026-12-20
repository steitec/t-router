/* Counters and filter in the packet path.
 * SPDX-FileCopyrightText: 2026 martin-ger
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_netif.h"

/* Safe to call again after an interface was restarted */
void hooks_install(esp_netif_t *sta, esp_netif_t *ap);
void hooks_set_ap_ip(uint32_t ip); /* network byte order */
void hooks_uplink_bytes(uint64_t *received, uint64_t *sent);
void hooks_client_connected(const uint8_t *mac);
void hooks_client_bytes(const uint8_t *mac, uint64_t *to_client, uint64_t *from_client);
