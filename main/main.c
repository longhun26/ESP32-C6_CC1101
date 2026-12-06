#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "driver/gpio.h"

#include "board_pins.h"
#include "board_io.h"
#include "cc1101.h"
#include "wifi_mgr.h"
#include "http_srv.h"

static const char *TAG = "app_main";

static void on_cc1101_rx(const cc1101_rx_packet_t *pkt, void *arg)
{
    board_led_notify(LED_STATE_RX_FLASH);
    ESP_LOGI(TAG, "RX #%lu len=%u rssi=%d dBm crc=%d",
             (unsigned long)pkt->seq, pkt->len, pkt->rssi_dbm, pkt->crc_ok);
}

static void button_task(void *arg)
{
    int prev = 1;
    int64_t press_start = 0;

    while (1) {
        int lvl = gpio_get_level(BOARD_PIN_BUTTON);
        if (prev == 1 && lvl == 0) {
            press_start = xTaskGetTickCount();
        } else if (prev == 0 && lvl == 1) {
            TickType_t dur_ms = (xTaskGetTickCount() - press_start) * portTICK_PERIOD_MS;
            if (dur_ms >= 3000) {
                /* Long press >= 3s: clear STA Wi-Fi credentials */
                ESP_LOGW(TAG, "Button long press: clearing Wi-Fi STA credentials");
                wifi_mgr_set_sta("", "");
            } else if (dur_ms >= 50) {
                /* Short press: send a quick ping packet */
                const char *ping = "PING_CC1101";
                board_led_notify(LED_STATE_TX_FLASH);
                cc1101_transmit((const uint8_t *)ping, 11);
            }
        }
        prev = lvl;
        vTaskDelay(pdMS_TO_TICKS(30));
    }
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    ESP_ERROR_CHECK(board_io_init());
    ESP_ERROR_CHECK(wifi_mgr_init());

    cc1101_config_t rf_cfg;
    if (cc1101_load_config_nvs(&rf_cfg) != ESP_OK) {
        cc1101_get_default_config(&rf_cfg);
    }

    cc1101_register_rx_callback(on_cc1101_rx, NULL);
    if (cc1101_init(&rf_cfg) == ESP_OK) {
        board_led_notify(rf_cfg.continuous_rx ? LED_STATE_RX_ACTIVE : LED_STATE_IDLE);
    } else {
        ESP_LOGE(TAG, "CC1101 not detected on SPI! Check hardware.");
        board_led_notify(LED_STATE_ERROR);
    }

    ESP_ERROR_CHECK(http_srv_start());

    xTaskCreate(button_task, "button_task", 3072, NULL, 5, NULL);
    ESP_LOGI(TAG, "System ready. Connect to SoftAP and open http://192.168.4.1");
}
