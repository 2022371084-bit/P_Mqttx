idf_component_register(
    SRCS "mqttx.c"
    INCLUDE_DIRS "."
    REQUIRES driver freertos esp_event esp_system mqtt nvs_flash esp-tls spiffs esp_wifi esp_netif
)
