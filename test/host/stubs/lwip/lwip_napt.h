#pragma once
#include <stdint.h>
#define IP_PORTMAP_MAX 32
uint8_t ip_portmap_add(uint8_t proto, uint32_t maddr, uint16_t mport, uint32_t daddr, uint16_t dport);
uint8_t ip_portmap_remove(uint8_t proto, uint16_t mport);
