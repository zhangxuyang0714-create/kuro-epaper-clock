idf_component_register(
    SRCS "board_bsp_esp32s3.c"
    INCLUDE_DIRS "."
    REQUIRES driver esp_driver_gpio esp_driver_spi esp_driver_i2c esp_adc esp_timer power_manager settings time_service maintenance
)
