// Access data of a WireGuard service and the reader for .conf files (host tests in test/host).
// IP addresses are in host byte order.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { VPN_KIND_WARP, VPN_KIND_FILE } vpn_kind_t;

#define VP_VERSION 1
#define VP_PORTS 4
typedef struct {  // stored as it is: change VP_VERSION with the layout
    uint32_t version;
    uint8_t private_key[32], peer_key[32], preshared_key[32];
    bool has_preshared;
    uint8_t reserved[3];  // client id of WARP
    uint32_t ip, dns;
    char host[64];  // name or address of the server
    uint16_t ports[VP_PORTS];  // tried one after the other, 0 = end
    uint16_t mtu, keepalive;
    char name[32];  // shown
    char id[48], token[48];  // WARP registration, needed to delete it
} vpn_profile_t;

bool vp_valid(const vpn_profile_t *p);
// Returns NULL or what is wrong with the file.
const char *vp_parse_conf(const char *text, vpn_profile_t *out);
bool vp_key_decode(const char *text, uint8_t out[32]);  // 44 characters of base64
void vp_key_encode(const uint8_t key[32], char out[45]);

#ifdef __cplusplus
}
#endif
