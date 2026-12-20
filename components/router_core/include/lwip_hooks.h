// Included by lwIP (ESP_IDF_LWIP_HOOK_FILENAME, see the main CMakeLists.txt)
#pragma once

struct pbuf;
struct netif;
int trouter_ip4_input(struct pbuf *p, struct netif *inp);  // 1 = dropped
#define LWIP_HOOK_IP4_INPUT trouter_ip4_input
