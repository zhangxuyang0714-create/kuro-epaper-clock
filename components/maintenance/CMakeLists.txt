idf_component_register(
    SRCS "kuro_maint.c"
    INCLUDE_DIRS "."
    REQUIRES settings time_service esp_http_server esp_wifi esp_netif esp_event lwip esp_timer esp_driver_gpio
)
