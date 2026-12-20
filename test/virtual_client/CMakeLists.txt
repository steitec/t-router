idf_component_register(SRCS "virtual_client.c" "demo.c" INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_netif lwip esp_timer router_tables router_core settings vpn)
foreach(f settings_get router_get_status router_get_clients router_scan_results trouter_ip4_input probe_uplink)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${f}")
endforeach()
