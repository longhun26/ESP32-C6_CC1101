#include "board_io.h"
#include "board_pins.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/rmt_tx.h"
#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "board_io";

static rmt_channel_handle_t s_led_chan = NULL;
static rmt_encoder_handle_t s_led_encoder = NULL;
static board_led_state_t s_base_state = LED_STATE_IDLE;
static volatile uint32_t s_flash_ticks = 0;
static board_led_state_t s_flash_state = LED_STATE_IDLE;

/* SK6805D-EC3227 uses WS2812-compatible GRB timing at 10 MHz RMT clock (1 tick = 100 ns) */
static void send_grb(uint8_t r, uint8_t g, uint8_t b)
{
    if (!s_led_chan || !s_led_encoder) return;

    uint8_t grb[3] = { g, r, b };
    rmt_transmit_config_t tx_cfg = {
        .loop_count = 0,
    };
    rmt_transmit(s_led_chan, s_led_encoder, grb, sizeof(grb), &tx_cfg);
    rmt_tx_wait_all_done(s_led_chan, pdMS_TO_TICKS(20));
}

void board_led_set_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    send_grb(r, g, b);
}

void board_led_notify(board_led_state_t state)
{
    if (state == LED_STATE_TX_FLASH || state == LED_STATE_RX_FLASH) {
        s_flash_state = state;
        s_flash_ticks = 3; /* ~150ms flash */
    } else {
        s_base_state = state;
    }
}

static void led_task(void *arg)
{
    uint32_t tick = 0;
    while (1) {
        if (s_flash_ticks > 0) {
            s_flash_ticks--;
            if (s_flash_state == LED_STATE_TX_FLASH) {
                send_grb(32, 8, 0); /* Amber/Red TX */
            } else {
                send_grb(0, 32, 32); /* Cyan RX packet */
            }
        } else {
            switch (s_base_state) {
                case LED_STATE_RX_ACTIVE:
                    /* Gentle green breathing */
                    send_grb(0, (tick % 20 < 10) ? 12 : 4, 0);
                    break;
                case LED_STATE_ERROR:
                    send_grb((tick % 6 < 3) ? 24 : 0, 0, 0);
                    break;
                case LED_STATE_IDLE:
                default:
                    send_grb(0, 0, 10); /* Dim blue idle */
                    break;
            }
        }
        tick++;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

esp_err_t board_io_init(void)
{
    /* Configure user button on GPIO9 (external 4.7k pull-up on schematic) */
    gpio_config_t btn_cfg = {
        .pin_bit_mask = (1ULL << BOARD_PIN_BUTTON),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&btn_cfg);

    /* Configure RMT TX for SK6805D-EC3227 on GPIO19 */
    rmt_tx_channel_config_t tx_chan_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .gpio_num = BOARD_PIN_LED_DI,
        .mem_block_symbols = 64,
        .resolution_hz = 10 * 1000 * 1000, /* 10 MHz = 0.1 us/tick */
        .trans_queue_depth = 4,
    };
    esp_err_t err = rmt_new_tx_channel(&tx_chan_cfg, &s_led_chan);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "rmt_new_tx_channel failed: %s", esp_err_to_name(err));
        return err;
    }

    rmt_bytes_encoder_config_t bytes_enc_cfg = {
        .bit0 = {
            .level0 = 1,
            .duration0 = 3,  /* 0.3 us */
            .level1 = 0,
            .duration1 = 9,  /* 0.9 us */
        },
        .bit1 = {
            .level0 = 1,
            .duration0 = 9,  /* 0.9 us */
            .level1 = 0,
            .duration1 = 3,  /* 0.3 us */
        },
        .flags.msb_first = 1,
    };
    ESP_ERROR_CHECK(rmt_new_bytes_encoder(&bytes_enc_cfg, &s_led_encoder));
    ESP_ERROR_CHECK(rmt_enable(s_led_chan));

    send_grb(0, 0, 10);
    xTaskCreate(led_task, "led_task", 2048, NULL, 3, NULL);
    return ESP_OK;
}
