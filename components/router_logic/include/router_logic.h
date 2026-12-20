// Hardware-free logic of t-router (host tests in test/host). IP addresses are in host byte order.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RL_PSK_LEN 12

bool rl_valid_ssid(const char *ssid);  // 1-32 bytes
bool rl_valid_psk(const char *psk);    // WPA2 passphrase: 8-63 printable ASCII characters

bool rl_parse_ip(const char *text, uint32_t *ip);
bool rl_parse_port(const char *text, uint16_t *port);  // 1-65535
void rl_format_ip(uint32_t ip, char out[16]);
bool rl_valid_netmask(uint32_t mask);

bool rl_subnets_overlap(uint32_t ip_a, uint32_t mask_a, uint32_t ip_b, uint32_t mask_b);
// Router address (always /24) that does not collide with the uplink; keeps `current` if possible.
uint32_t rl_pick_ap_ip(uint32_t uplink_ip, uint32_t uplink_mask, uint32_t current);
uint32_t rl_move_ip(uint32_t ip, uint32_t new_ap_ip);  // same last number in the new /24
bool rl_valid_ap_ip(uint32_t ip);                      // private address, last number 1-254
bool rl_reservation_ok(uint32_t ip, uint32_t ap_ip);   // same /24, not .0, .255 or the router

uint32_t rl_retry_delay_ms(unsigned attempt);  // 0 = first retry

// Text of a WiFi QR code. Returns the length or -1 if it does not fit.
int rl_wifi_qr_text(char *out, size_t size, const char *ssid, const char *psk, bool hidden);
// Password from random bytes, without characters that are easily mixed up.
void rl_make_psk(char out[RL_PSK_LEN + 1], const uint8_t rnd[RL_PSK_LEN]);

uint32_t rl_rate_bps(uint64_t before, uint64_t now, uint32_t ms);  // 0 if the counter was reset
void rl_format_bytes(uint64_t bytes, char *out, size_t size);
void rl_format_rate(uint32_t bps, char *out, size_t size);

#ifdef __cplusplus
}
#endif
