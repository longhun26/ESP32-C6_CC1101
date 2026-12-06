#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CC1101_MOD_2FSK = 0,
    CC1101_MOD_GFSK = 1,
    CC1101_MOD_ASK_OOK = 3,
    CC1101_MOD_4FSK = 4,
    CC1101_MOD_MSK = 7,
} cc1101_mod_t;

typedef enum {
    CC1101_SYNC_NONE = 0,          /* No preamble/sync */
    CC1101_SYNC_15_16 = 1,         /* 15/16 sync word bits detected */
    CC1101_SYNC_16_16 = 2,         /* 16/16 sync word bits detected */
    CC1101_SYNC_30_32 = 3,         /* 30/32 sync word bits detected */
    CC1101_SYNC_CARRIER = 4,       /* No preamble/sync, carrier-sense above threshold */
    CC1101_SYNC_15_16_CS = 5,      /* 15/16 + carrier-sense */
    CC1101_SYNC_16_16_CS = 6,      /* 16/16 + carrier-sense */
    CC1101_SYNC_30_32_CS = 7,      /* 30/32 + carrier-sense */
} cc1101_sync_mode_t;

typedef enum {
    CC1101_RF_IDLE = 0,
    CC1101_RF_RX = 1,
    CC1101_RF_TX = 2,
} cc1101_rf_mode_t;

typedef struct {
    float freq_mhz;             /* Carrier frequency in MHz (e.g. 433.920) */
    cc1101_mod_t modulation;    /* Modulation format */
    float datarate_kbps;        /* Data rate in kBaud (0.6 - 500.0) */
    float deviation_khz;        /* Frequency deviation in kHz (1.58 - 380.85) */
    float rx_bw_khz;            /* RX channel filter bandwidth in kHz (58 - 812) */
    uint8_t channel;            /* Channel number 0..255 */
    float ch_spacing_khz;       /* Channel spacing in kHz (25.39 - 405.45) */
    cc1101_sync_mode_t sync_mode; /* Sync word qualifier mode */
    uint16_t sync_word;         /* 16-bit sync word (default 0xD391) */
    bool variable_len;          /* true = variable packet length, false = fixed */
    uint8_t pkt_len;            /* Fixed length or max variable length (1..61) */
    bool crc_en;                /* Enable CRC calculation in TX and check in RX */
    bool drop_crc_err;          /* Drop packets that fail CRC check (CRC_AUTOFLUSH) */
    bool white_data;            /* Enable data whitening */
    uint8_t addr_chk;           /* 0=none, 1=check no bcast, 2=check+0x00, 3=check+0x00/0xFF */
    uint8_t dev_addr;           /* Device address for address filtering */
    int8_t tx_power_dbm;        /* -30, -20, -15, -10, 0, 5, 7, 10 */
    bool continuous_rx;         /* Auto-enter RX after init and after TX */
} cc1101_config_t;

typedef struct {
    uint32_t seq;
    int64_t timestamp_ms;
    uint8_t len;
    uint8_t data[64];
    int16_t rssi_dbm;
    uint8_t lqi;
    bool crc_ok;
} cc1101_rx_packet_t;

typedef struct {
    bool detected;
    uint8_t partnum;
    uint8_t version;
    uint8_t marcstate;
    int16_t rssi_dbm;
    bool rx_active;
    uint32_t rx_count;
    uint32_t tx_count;
    uint32_t rx_crc_err_count;
} cc1101_status_t;

typedef void (*cc1101_rx_cb_t)(const cc1101_rx_packet_t *pkt, void *arg);

void cc1101_get_default_config(cc1101_config_t *cfg);
esp_err_t cc1101_init(const cc1101_config_t *initial_cfg);
esp_err_t cc1101_apply_config(const cc1101_config_t *cfg);
void cc1101_get_config(cc1101_config_t *out_cfg);

esp_err_t cc1101_save_config_nvs(const cc1101_config_t *cfg);
esp_err_t cc1101_load_config_nvs(cc1101_config_t *cfg);

esp_err_t cc1101_set_rx_enabled(bool enable);
esp_err_t cc1101_transmit(const uint8_t *data, size_t len);
esp_err_t cc1101_get_status(cc1101_status_t *out_status);

void cc1101_register_rx_callback(cc1101_rx_cb_t cb, void *arg);
size_t cc1101_get_rx_history(cc1101_rx_packet_t *out_buf, size_t max_items, uint32_t since_seq);
void cc1101_clear_rx_history(void);

#ifdef __cplusplus
}
#endif
