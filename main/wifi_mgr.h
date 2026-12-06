#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char ap_ssid[33];
    char ap_ip[16];
    bool sta_configured;
    bool sta_connected;
    char sta_ssid[33];
    char sta_ip[16];
} wifi_mgr_info_t;

esp_err_t wifi_mgr_init(void);
esp_err_t wifi_mgr_set_sta(const char *ssid, const char *password);
void wifi_mgr_get_info(wifi_mgr_info_t *out_info);

#ifdef __cplusplus
}
#endif
