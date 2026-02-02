idf_component_register(SRCS "main.cpp"
                    INCLUDE_DIRS "."
                    REQUIRES audio nvs_flash json arduino-esp32 esp_wifi)

target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_log_write" "-Wl,--wrap=esp_log_writev")
