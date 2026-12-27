idf_component_register(SRCS "main.c" "sh1106_i2c.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_driver_gpio esp_driver_i2c esp_wifi esp_netif esp_event esp_http_server esp_timer nvs_flash)