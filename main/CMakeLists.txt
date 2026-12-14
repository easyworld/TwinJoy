idf_component_register(SRCS "main.c" INCLUDE_DIRS "." PRIV_REQUIRES esp_hw_support bt nvs_flash esp_timer mbedtls esp_driver_usb_serial_jtag esp_driver_uart)
if(NOT CONFIG_IDF_TARGET_ESP32C6)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=r_llm_is_dev_connected")
endif()
