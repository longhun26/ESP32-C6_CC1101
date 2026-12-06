#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LED_STATE_IDLE = 0,
    LED_STATE_RX_ACTIVE,
    LED_STATE_TX_FLASH,
    LED_STATE_RX_FLASH,
    LED_STATE_ERROR,
} board_led_state_t;

esp_err_t board_io_init(void);
void board_led_set_rgb(uint8_t r, uint8_t g, uint8_t b);
void board_led_notify(board_led_state_t state);

#ifdef __cplusplus
}
#endif
