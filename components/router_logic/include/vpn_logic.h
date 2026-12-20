// Hardware-free decisions of the VPN (host tests in test/host). IP addresses are in host byte order.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool on;         // VPN switched on
    bool lock;       // no internet without VPN
    bool uplink_up;
    bool trusted;    // the current network needs no VPN
    bool login;      // the user opened the internet for a login page
} vl_input_t;

bool vl_want_tunnel(const vl_input_t *in);
bool vl_tunnel_only(const vl_input_t *in);  // devices may only use the tunnel

// May a packet of a device leave? via_tunnel: its route leads into the tunnel right now.
bool vl_packet_ok(bool tunnel_only, bool via_tunnel, uint32_t dst, uint32_t ap_ip, uint32_t uplink_ip,
                  uint32_t uplink_mask, bool forward_reply);

// Limits the segment size in a TCP SYN so that packets fit into the tunnel. ip: IPv4 packet.
void vl_clamp_mss(uint8_t *ip, size_t len, uint16_t mss);

// MAC address for a foreign network from a hash of the device's secret and the network's name
void vl_private_mac(const uint8_t hash[6], uint8_t mac[6]);

// Answer to the test request: is there a login page in between?
typedef enum { PROBE_NO_ANSWER, PROBE_INTERNET, PROBE_LOGIN } vl_probe_t;
vl_probe_t vl_probe(int http_status);  // <= 0: no answer
// "Sun, 20 Dec 2026 12:00:00 GMT" -> seconds since 1970, 0 if invalid or implausible
int64_t vl_http_date(const char *text);

#ifdef __cplusplus
}
#endif
