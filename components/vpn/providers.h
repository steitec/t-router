// Where the free VPN is: a list that can be corrected in the repository without new firmware. It holds no
// access data. A list counts only with a valid signature and a higher version than the one in use.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "vpn_profile.h"

typedef struct {
    uint32_t version;
    char api[16];              // of Cloudflare's registration
    char server[64];           // "" = as told at the registration
    uint16_t ports[VP_PORTS];  // 0 = end
    char off[96];              // not empty: the service is gone, text for the user
} providers_t;

extern const providers_t providers_builtin;

// Without hardware (host tests). Returns false and leaves *out alone if anything is wrong.
bool providers_parse(const char *json, providers_t *out);

#define PROVIDERS_MAX 4096
bool providers_possible(void);  // false: this firmware has no key to check a list
void providers_load(providers_t *out);  // stored or built-in
// Downloads a list. true = a newer one was stored and is in *current.
bool providers_update(providers_t *current);
