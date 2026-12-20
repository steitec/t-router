// Registration at Cloudflare WARP, openly as t-router. Only after the user accepted the terms.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "vpn_profile.h"

bool warp_register(vpn_profile_t *out, char *error, size_t size);
bool warp_delete(const vpn_profile_t *p);
