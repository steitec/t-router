idf_component_register(SRCS "ui_kit.cpp" "page_home.cpp" "page_uplink.cpp" "page_wifi.cpp" "page_devices.cpp" "page_more.cpp"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES crash_log lvgl__lvgl tdeck_hw tboot_api router_core router_tables settings router_logic
                                     esp_app_format esp_system)
