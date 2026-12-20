// Asks a test address on the uplink, past the tunnel, whether a login page is in between.
#pragma once

#include "vpn_logic.h"

// Sets the clock from the answer if it is not set yet. Takes up to about 8 s.
vl_probe_t probe_uplink(const char *host, uint16_t port);
