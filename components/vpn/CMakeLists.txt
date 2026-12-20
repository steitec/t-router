idf_component_register(SRCS "vpn.c" "tunnel.c" "probe.c" "warp.c" "providers.c" "providers_parse.c" INCLUDE_DIRS "include"
                       REQUIRES router_logic esp_common
                       PRIV_REQUIRES esp_wireguard router_core settings esp_netif lwip esp_timer esp_http_client mbedtls json)
