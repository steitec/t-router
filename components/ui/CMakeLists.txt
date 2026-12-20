idf_component_register(SRCS "ui_kit.cpp" "page_home.cpp" "page_uplink.cpp" "page_wifi.cpp" "page_devices.cpp" "page_more.cpp" "page_vpn.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES lvgl__lvgl
                       PRIV_REQUIRES vpn crash_log tdeck_hw tboot_api router_core router_tables settings router_logic
                                     esp_app_format esp_system)
