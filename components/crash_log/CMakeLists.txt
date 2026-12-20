idf_component_register(SRCS "crash_log.c" INCLUDE_DIRS "include" PRIV_REQUIRES esp_system esp_timer settings)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
