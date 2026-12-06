#include "wifi_mgr.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_mac.h"
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "wifi_mgr";

#define NVS_WIFI_NS     "wifi_cfg"
#define NVS_STA_SSID    "sta_ssid"
#define NVS_STA_PASS    "sta_pass"

static wifi_mgr_info_t s_info = { 0 };
static esp_netif_t *s_ap_netif = NULL;
static esp_netif_t *s_sta_netif = NULL;
static int s_retry_cnt = 0;

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT) {
        if (event_id == WIFI_EVENT_STA_START) {
            if (s_info.sta_configured) {
                esp_wifi_connect();
            }
        } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
            s_info.sta_connected = false;
            s_info.sta_ip[0] = '\0';
            if (s_info.sta_configured && s_retry_cnt < 10) {
                s_retry_cnt++;
                esp_wifi_connect();
            }
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        snprintf(s_info.sta_ip, sizeof(s_info.sta_ip), IPSTR, IP2STR(&event->ip_info.ip));
        s_info.sta_connected = true;
        s_retry_cnt = 0;
        ESP_LOGI(TAG, "STA connected, IP: %s", s_info.sta_ip);
    }
}

esp_err_t wifi_mgr_init(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    s_ap_netif = esp_netif_create_default_wifi_ap();
    s_sta_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                        &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                        &wifi_event_handler, NULL, NULL));

    uint8_t mac[6] = { 0 };
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_info.ap_ssid, sizeof(s_info.ap_ssid), "ESP32C6-CC1101-%02X%02X", mac[4], mac[5]);
    snprintf(s_info.ap_ip, sizeof(s_info.ap_ip), "192.168.4.1");

    wifi_config_t ap_cfg = {
        .ap = {
            .channel = 6,
            .max_connection = 4,
            .authmode = WIFI_AUTH_OPEN,
        },
    };
    memcpy(ap_cfg.ap.ssid, s_info.ap_ssid, strlen(s_info.ap_ssid));
    ap_cfg.ap.ssid_len = strlen(s_info.ap_ssid);

    /* Load saved STA credentials if any */
    char sta_ssid[33] = { 0 };
    char sta_pass[65] = { 0 };
    nvs_handle_t h;
    if (nvs_open(NVS_WIFI_NS, NVS_READONLY, &h) == ESP_OK) {
        size_t slen = sizeof(sta_ssid);
        size_t plen = sizeof(sta_pass);
        if (nvs_get_str(h, NVS_STA_SSID, sta_ssid, &slen) == ESP_OK && strlen(sta_ssid) > 0) {
            nvs_get_str(h, NVS_STA_PASS, sta_pass, &plen);
            s_info.sta_configured = true;
            strncpy(s_info.sta_ssid, sta_ssid, sizeof(s_info.sta_ssid) - 1);
        }
        nvs_close(h);
    }

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg));

    if (s_info.sta_configured) {
        wifi_config_t sta_cfg = { 0 };
        strncpy((char *)sta_cfg.sta.ssid, sta_ssid, sizeof(sta_cfg.sta.ssid) - 1);
        strncpy((char *)sta_cfg.sta.password, sta_pass, sizeof(sta_cfg.sta.password) - 1);
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
    }

    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "SoftAP started: SSID=%s, IP=%s", s_info.ap_ssid, s_info.ap_ip);
    return ESP_OK;
}

esp_err_t wifi_mgr_set_sta(const char *ssid, const char *password)
{
    if (!ssid) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_WIFI_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    nvs_set_str(h, NVS_STA_SSID, ssid);
    nvs_set_str(h, NVS_STA_PASS, password ? password : "");
    nvs_commit(h);
    nvs_close(h);

    s_info.sta_connected = false;
    s_info.sta_ip[0] = '\0';
    s_retry_cnt = 0;

    if (strlen(ssid) == 0) {
        s_info.sta_configured = false;
        s_info.sta_ssid[0] = '\0';
        esp_wifi_disconnect();
        return ESP_OK;
    }

    s_info.sta_configured = true;
    memset(s_info.sta_ssid, 0, sizeof(s_info.sta_ssid));
    strncpy(s_info.sta_ssid, ssid, sizeof(s_info.sta_ssid) - 1);

    wifi_config_t sta_cfg = { 0 };
    strncpy((char *)sta_cfg.sta.ssid, ssid, sizeof(sta_cfg.sta.ssid) - 1);
    if (password) {
        strncpy((char *)sta_cfg.sta.password, password, sizeof(sta_cfg.sta.password) - 1);
    }
    esp_wifi_disconnect();
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
    return esp_wifi_connect();
}

void wifi_mgr_get_info(wifi_mgr_info_t *out_info)
{
    if (out_info) {
        *out_info = s_info;
    }
}
