// Passes DNS queries of the devices to the uplink's server. Devices always use the router's address,
// so their setting stays right when the uplink changes or comes up later.
#pragma once

#include <stdint.h>

void dns_forward_start(void);
// Network byte order, 0 = off. iface: name of the only interface the questions may use, "" = any.
void dns_forward_set(uint32_t ap_ip, uint32_t server, const char *iface);
