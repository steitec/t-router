// The WireGuard interface. One task only.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "vpn_profile.h"

struct netif;
bool tunnel_open(const vpn_profile_t *p);
void tunnel_close(void);
void tunnel_connect(uint32_t server, uint16_t port);  // new handshake, the old session ends
bool tunnel_up(void);
struct netif *tunnel_netif(void);  // NULL if closed
void tunnel_make_keys(uint8_t private_key[32], uint8_t public_key[32]);
