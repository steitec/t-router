idf_component_register(SRCS "router.c" "netif_hooks.c" "dns_forward.c" INCLUDE_DIRS "include"
                       REQUIRES esp_common router_tables settings router_logic
                       PRIV_REQUIRES esp_system esp_wifi esp_netif esp_event esp_timer lwip dhcpserver mbedtls esp_hw_support)
