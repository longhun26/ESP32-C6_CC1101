idf_component_register(
    SRCS
        "main.c"
        "cc1101.c"
        "board_io.c"
        "wifi_mgr.c"
        "http_srv.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        driver
        esp_wifi
        esp_netif
        esp_event
        esp_http_server
        nvs_flash
        json
        esp_timer
)
