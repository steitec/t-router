# Third-party code

t-router itself is MIT licensed (see [LICENSE](LICENSE)). The idea comes from
[esp32_nat_router](https://github.com/martin-ger/esp32_nat_router) by martin-ger. That repository has no overall
license, so **no code was taken from it**. The router modules come from its sister project, which is MIT licensed.

| Code here | Origin | License | Changes |
|---|---|---|---|
| `components/router_tables/portmap.*` | [esp32_ethernet_router](https://github.com/martin-ger/esp32_ethernet_router) `f9d4d3d`, `main/portmap.c`, `include/portmap.h` | MIT, (c) 2026 martin-ger | own storage, no VPN, NAT table rebuilt as a whole, move to another subnet |
| `components/router_tables/dhcp_manager.c`, `dhcp_reservations.h` | same, `main/dhcp_manager.c`, `include/dhcp_reservations.h` | MIT, (c) 2026 martin-ger | own storage, no isolation, duplicates rejected, move to another subnet |
| `components/router_core/netif_hooks.*` | same, `main/netif_hooks.c` | MIT, (c) 2026 martin-ger | access point instead of Ethernet, counters only, filter for the own subnet, kill switch for the VPN |
| `components/dhcpserver/` | same, `components/dhcpserver/`, based on ESP-IDF | Apache-2.0, (c) Espressif Systems | fixed IPs outside of the pool, outdated leases are dropped (marked `t-router:`) |
| `components/esp_wireguard/` | [esp_wireguard_idf_5.5.x](https://github.com/martin-ger/esp_wireguard_idf_5.5.x) `7bf85b2`, based on [wireguard-lwip](https://github.com/smartalock/wireguard-lwip) | BSD-3-Clause, (c) 2021 Daniel Hope, Kenta Ida; X25519: MIT, (c) Cryptography Research; Poly1305, BLAKE2s, NaCl: public domain or RFC code | server part and ESP-IDF wrapper removed, client id of WARP in the packet header, detection of a dead tunnel (marked `t-router:`) |
| `components/tboot_api/include/` | [t-boot](https://github.com/steitec/t-boot), `lib/TBootApi` | MIT, (c) 2026 Ralf Steinert | none |
| `components/battery_gauge/` | [t-boot](https://github.com/steitec/t-boot), `lib/BatteryGauge` | MIT, (c) 2026 Ralf Steinert | none |
| input, sleep and screen building blocks | rewritten after [t-ssh](https://github.com/steitec/t-ssh) | MIT, (c) 2026 Ralf Steinert | ESP-IDF instead of Arduino |

Linked into the firmware, not part of this repository:

| Library | License |
|---|---|
| [ESP-IDF](https://github.com/espressif/esp-idf) 5.5.4 with FreeRTOS, lwIP, Mbed TLS, cJSON, FatFs, wpa_supplicant | Apache-2.0, MIT, BSD-3-Clause; WiFi libraries: Espressif binary license (for use on Espressif chips) |
| [LVGL](https://github.com/lvgl/lvgl) 9.2 | MIT, (c) LVGL Kft |
| QR Code generator (in LVGL) | MIT, (c) Project Nayuki |
| Montserrat font and Font Awesome 5 symbols (in LVGL) | SIL Open Font License 1.1 |

"WireGuard" is a registered trademark of Jason A. Donenfeld. "Cloudflare" and "WARP" are trademarks of Cloudflare, Inc.
t-router is an independent project, neither made nor endorsed by either of them.

License texts: [licenses/](licenses).
