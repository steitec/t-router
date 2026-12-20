idf_component_register(SRCS "dhcp_manager.c" "portmap.c" INCLUDE_DIRS "include" REQUIRES esp_common PRIV_REQUIRES settings router_logic lwip esp_netif)
