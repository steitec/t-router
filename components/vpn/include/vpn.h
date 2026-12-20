// VPN for the uplink: WireGuard tunnel, registration at Cloudflare WARP, check for login pages. The kill
// switch is in router_core and works without this component's task. Callable from any task.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "vpn_profile.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    VPN_OFF,
    VPN_NO_UPLINK,
    VPN_TRUSTED,      // this network needs no VPN
    VPN_SETUP,        // no access data yet; see error
    VPN_REGISTERING,
    VPN_CONNECTING,
    VPN_ON,
    VPN_LOGIN,        // this network wants a login first
    VPN_LOGIN_OPEN,   // internet open without VPN, router_status_t.login_ms
    VPN_UNREACHABLE,  // every port tried, still trying
} vpn_state_t;

typedef struct {
    vpn_state_t state;
    char provider[32];
    char error[64];   // last problem, "" = none
    bool registered;  // WARP access data are stored
    bool can_update;  // new server data may help, see vpn_update_providers()
    bool have_file;   // data from an own file are stored
} vpn_status_t;

void vpn_start(void);
void vpn_get_status(vpn_status_t *out);

// The user accepted Cloudflare's terms: switch on and register if necessary. Nothing is sent to Cloudflare before.
void vpn_accept_warp(void);
esp_err_t vpn_use_file(const vpn_profile_t *p);  // store it and switch on
void vpn_apply(void);                            // after settings_save()
void vpn_update_providers(void);                 // look for new server data now, if necessary without the VPN
void vpn_delete_registration(void);              // at Cloudflare and here

#ifdef __cplusplus
}
#endif
