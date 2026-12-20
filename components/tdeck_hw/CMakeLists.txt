idf_component_register(SRCS "display.cpp" "input.cpp" "power.cpp" INCLUDE_DIRS "include"
                       REQUIRES lvgl__lvgl
                       PRIV_REQUIRES esp_lcd esp_driver_gpio esp_driver_spi esp_driver_i2c esp_adc esp_timer tboot_api)
