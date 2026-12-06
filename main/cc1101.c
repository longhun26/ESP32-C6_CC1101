#include "cc1101.h"
#include "board_pins.h"

#include <math.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "nvs.h"

static const char *TAG = "cc1101";

/* CC1101 Configuration Registers */
#define CC1101_IOCFG2       0x00
#define CC1101_IOCFG1       0x01
#define CC1101_IOCFG0       0x02
#define CC1101_FIFOTHR      0x03
#define CC1101_SYNC1        0x04
#define CC1101_SYNC0        0x05
#define CC1101_PKTLEN       0x06
#define CC1101_PKTCTRL1     0x07
#define CC1101_PKTCTRL0     0x08
#define CC1101_ADDR         0x09
#define CC1101_CHANNR       0x0A
#define CC1101_FSCTRL1      0x0B
#define CC1101_FSCTRL0      0x0C
#define CC1101_FREQ2        0x0D
#define CC1101_FREQ1        0x0E
#define CC1101_FREQ0        0x0F
#define CC1101_MDMCFG4      0x10
#define CC1101_MDMCFG3      0x11
#define CC1101_MDMCFG2      0x12
#define CC1101_MDMCFG1      0x13
#define CC1101_MDMCFG0      0x14
#define CC1101_DEVIATN      0x15
#define CC1101_MCSM2        0x16
#define CC1101_MCSM1        0x17
#define CC1101_MCSM0        0x18
#define CC1101_FOCCFG       0x19
#define CC1101_BSCFG        0x1A
#define CC1101_AGCCTRL2     0x1B
#define CC1101_AGCCTRL1     0x1C
#define CC1101_AGCCTRL0     0x1D
#define CC1101_WOREVT1      0x1E
#define CC1101_WOREVT0      0x1F
#define CC1101_WORCTRL      0x20
#define CC1101_FREND1       0x21
#define CC1101_FREND0       0x22
#define CC1101_FSCAL3       0x23
#define CC1101_FSCAL2       0x24
#define CC1101_FSCAL1       0x25
#define CC1101_FSCAL0       0x26
#define CC1101_RCCTRL1      0x27
#define CC1101_RCCTRL0      0x28
#define CC1101_FSTEST       0x29
#define CC1101_PTEST        0x2A
#define CC1101_AGCTEST      0x2B
#define CC1101_TEST2        0x2C
#define CC1101_TEST1        0x2D
#define CC1101_TEST0        0x2E

/* Command Strobes */
#define CC1101_SRES         0x30
#define CC1101_SFSTXON      0x31
#define CC1101_SXOFF        0x32
#define CC1101_SCAL         0x33
#define CC1101_SRX          0x34
#define CC1101_STX          0x35
#define CC1101_SIDLE        0x36
#define CC1101_SWOR         0x38
#define CC1101_SPWD         0x39
#define CC1101_SFRX         0x3A
#define CC1101_SFTX         0x3B
#define CC1101_SWORRST      0x3C
#define CC1101_SNOP         0x3D

/* Status Registers (must be read with burst bit 0x40 set -> 0xF0..0xFD) */
#define CC1101_PARTNUM      0x30
#define CC1101_VERSION      0x31
#define CC1101_FREQEST      0x32
#define CC1101_LQI          0x33
#define CC1101_RSSI         0x34
#define CC1101_MARCSTATE    0x35
#define CC1101_WORTIME1     0x36
#define CC1101_WORTIME0     0x37
#define CC1101_PKTSTATUS    0x38
#define CC1101_VCO_VC_DAC   0x39
#define CC1101_TXBYTES      0x3A
#define CC1101_RXBYTES      0x3B

/* PATABLE & FIFO */
#define CC1101_PATABLE      0x3E
#define CC1101_FIFO         0x3F

#define CC1101_WRITE_SINGLE 0x00
#define CC1101_WRITE_BURST  0x40
#define CC1101_READ_SINGLE  0x80
#define CC1101_READ_BURST   0xC0

#define RX_HISTORY_SIZE     64
#define NVS_NAMESPACE       "cc1101_cfg"
#define NVS_KEY_CFG         "rf_cfg"

static spi_device_handle_t s_spi = NULL;
static SemaphoreHandle_t s_spi_mutex = NULL;
static SemaphoreHandle_t s_gdo0_sem = NULL;
static TaskHandle_t s_rx_task = NULL;

static cc1101_config_t s_cfg;
static bool s_detected = false;
static uint8_t s_partnum = 0;
static uint8_t s_version = 0;
static bool s_rx_active = false;
static volatile bool s_tx_in_progress = false;

static uint32_t s_rx_count = 0;
static uint32_t s_tx_count = 0;
static uint32_t s_rx_crc_err_count = 0;
static uint32_t s_rx_seq = 0;

static cc1101_rx_packet_t s_rx_hist[RX_HISTORY_SIZE];
static size_t s_rx_hist_head = 0;
static size_t s_rx_hist_count = 0;
static SemaphoreHandle_t s_hist_mutex = NULL;

static cc1101_rx_cb_t s_rx_cb = NULL;
static void *s_rx_cb_arg = NULL;

/* RF Switch & PA control (AS179-92LF U2/U4 + 2SK3078A Q2) */
static void rf_switch_set_mode(cc1101_rf_mode_t mode)
{
    switch (mode) {
        case CC1101_RF_TX:
            gpio_set_level(BOARD_PIN_RF_RX_EN, 0);
            gpio_set_level(BOARD_PIN_RF_TX_EN, 1);
            break;
        case CC1101_RF_RX:
            gpio_set_level(BOARD_PIN_RF_TX_EN, 0);
            gpio_set_level(BOARD_PIN_RF_RX_EN, 1);
            break;
        case CC1101_RF_IDLE:
        default:
            gpio_set_level(BOARD_PIN_RF_TX_EN, 0);
            gpio_set_level(BOARD_PIN_RF_RX_EN, 0);
            break;
    }
}

static inline void csn_low(void)
{
    gpio_set_level(BOARD_PIN_CC1101_CSN, 0);
    /* Wait up to 2ms for SO (MISO) to go low indicating crystal is stable */
    int64_t t0 = esp_timer_get_time();
    while (gpio_get_level(BOARD_PIN_CC1101_MISO) != 0) {
        if ((esp_timer_get_time() - t0) > 2000) {
            break;
        }
    }
}

static inline void csn_high(void)
{
    gpio_set_level(BOARD_PIN_CC1101_CSN, 1);
}

static esp_err_t spi_xfer(const uint8_t *tx, uint8_t *rx, size_t len)
{
    spi_transaction_t t = {
        .length = len * 8,
        .tx_buffer = tx,
        .rx_buffer = rx,
    };
    return spi_device_polling_transmit(s_spi, &t);
}

static uint8_t cc1101_strobe(uint8_t cmd)
{
    uint8_t rx = 0;
    csn_low();
    spi_xfer(&cmd, &rx, 1);
    csn_high();
    return rx;
}

static void cc1101_write_reg(uint8_t addr, uint8_t val)
{
    uint8_t tx[2] = { (uint8_t)(addr | CC1101_WRITE_SINGLE), val };
    csn_low();
    spi_xfer(tx, NULL, 2);
    csn_high();
}

static void cc1101_write_burst(uint8_t addr, const uint8_t *buf, size_t len)
{
    uint8_t hdr = (uint8_t)(addr | CC1101_WRITE_BURST);
    csn_low();
    spi_xfer(&hdr, NULL, 1);
    if (len > 0) {
        spi_xfer(buf, NULL, len);
    }
    csn_high();
}

static uint8_t cc1101_read_reg(uint8_t addr)
{
    uint8_t tx[2] = { (uint8_t)(addr | CC1101_READ_SINGLE), 0x00 };
    uint8_t rx[2] = { 0 };
    csn_low();
    spi_xfer(tx, rx, 2);
    csn_high();
    return rx[1];
}

static uint8_t cc1101_read_status(uint8_t addr)
{
    uint8_t tx[2] = { (uint8_t)(addr | CC1101_READ_BURST), 0x00 };
    uint8_t rx[2] = { 0 };
    csn_low();
    spi_xfer(tx, rx, 2);
    csn_high();
    return rx[1];
}

static void cc1101_read_burst(uint8_t addr, uint8_t *buf, size_t len)
{
    uint8_t hdr = (uint8_t)(addr | CC1101_READ_BURST);
    uint8_t dummy_tx[64] = { 0 };
    csn_low();
    spi_xfer(&hdr, NULL, 1);
    size_t offset = 0;
    while (offset < len) {
        size_t chunk = len - offset;
        if (chunk > sizeof(dummy_tx)) chunk = sizeof(dummy_tx);
        spi_xfer(dummy_tx, buf + offset, chunk);
        offset += chunk;
    }
    csn_high();
}

static void cc1101_reset(void)
{
    csn_high();
    esp_rom_delay_us(30);
    csn_low();
    esp_rom_delay_us(30);
    csn_high();
    esp_rom_delay_us(45);
    cc1101_strobe(CC1101_SRES);
    vTaskDelay(pdMS_TO_TICKS(5));
}

static int16_t convert_rssi_dbm(uint8_t raw)
{
    int16_t rssi = (raw >= 128) ? ((int16_t)raw - 256) : (int16_t)raw;
    return (rssi / 2) - 74;
}

static uint8_t select_pa_byte(int8_t dbm, float freq_mhz)
{
    /* 433 MHz band table (standard TI DN013 values for CC1101) */
    if (freq_mhz < 600.0f) {
        if (dbm <= -30) return 0x12;
        if (dbm <= -20) return 0x0E;
        if (dbm <= -15) return 0x1D;
        if (dbm <= -10) return 0x34;
        if (dbm <= 0)   return 0x60;
        if (dbm <= 5)   return 0x84;
        if (dbm <= 7)   return 0xC8;
        return 0xC0; /* +10 dBm */
    } else {
        /* 868/915 MHz band */
        if (dbm <= -30) return 0x03;
        if (dbm <= -20) return 0x0F;
        if (dbm <= -15) return 0x1E;
        if (dbm <= -10) return 0x27;
        if (dbm <= 0)   return 0x50;
        if (dbm <= 5)   return 0x81;
        if (dbm <= 7)   return 0xCB;
        return 0xC2; /* +10 dBm */
    }
}

static void calc_drate_regs(float drate_kbps, uint8_t *drate_e, uint8_t *drate_m)
{
    double drate_hz = (double)drate_kbps * 1000.0;
    if (drate_hz < 600.0) drate_hz = 600.0;
    if (drate_hz > 500000.0) drate_hz = 500000.0;

    double f_xosc = (double)CC1101_XOSC_FREQ_HZ;
    int e = (int)floor(log2(drate_hz * (double)(1 << 20) / f_xosc));
    if (e < 0) e = 0;
    if (e > 15) e = 15;

    double m_float = (drate_hz * (double)(1ULL << (28 - e)) / f_xosc) - 256.0;
    int m = (int)llround(m_float);
    if (m >= 256) {
        m = 0;
        if (e < 15) e++;
    }
    if (m < 0) m = 0;

    *drate_e = (uint8_t)e;
    *drate_m = (uint8_t)m;
}

static void calc_rxbw_regs(float bw_khz, uint8_t *chanbw_e, uint8_t *chanbw_m)
{
    /* BW = f_xosc / (8 * (4 + M) * 2^E) */
    double target_hz = (double)bw_khz * 1000.0;
    double best_err = 1e12;
    uint8_t best_e = 2, best_m = 0;

    for (uint8_t e = 0; e < 4; e++) {
        for (uint8_t m = 0; m < 4; m++) {
            double bw = (double)CC1101_XOSC_FREQ_HZ / (8.0 * (4.0 + m) * (double)(1 << e));
            double err = fabs(bw - target_hz);
            if (err < best_err) {
                best_err = err;
                best_e = e;
                best_m = m;
            }
        }
    }
    *chanbw_e = best_e;
    *chanbw_m = best_m;
}

static void calc_dev_regs(float dev_khz, uint8_t *dev_e, uint8_t *dev_m)
{
    /* f_dev = (f_xosc / 2^17) * (8 + M) * 2^E */
    double target_hz = (double)dev_khz * 1000.0;
    double best_err = 1e12;
    uint8_t best_e = 4, best_m = 7;

    for (uint8_t e = 0; e < 8; e++) {
        for (uint8_t m = 0; m < 8; m++) {
            double fdev = ((double)CC1101_XOSC_FREQ_HZ / 131072.0) * (8.0 + m) * (double)(1 << e);
            double err = fabs(fdev - target_hz);
            if (err < best_err) {
                best_err = err;
                best_e = e;
                best_m = m;
            }
        }
    }
    *dev_e = best_e;
    *dev_m = best_m;
}

static void calc_chanspc_regs(float spc_khz, uint8_t *spc_e, uint8_t *spc_m)
{
    /* df = (f_xosc / 2^18) * (256 + M) * 2^E */
    double target_hz = (double)spc_khz * 1000.0;
    double best_err = 1e12;
    uint8_t best_e = 2, best_m = 248;

    for (uint8_t e = 0; e < 4; e++) {
        double m_f = (target_hz * 262144.0 / ((double)CC1101_XOSC_FREQ_HZ * (double)(1 << e))) - 256.0;
        int m = (int)llround(m_f);
        if (m < 0) m = 0;
        if (m > 255) m = 255;
        double df = ((double)CC1101_XOSC_FREQ_HZ / 262144.0) * (256.0 + m) * (double)(1 << e);
        double err = fabs(df - target_hz);
        if (err < best_err) {
            best_err = err;
            best_e = e;
            best_m = (uint8_t)m;
        }
    }
    *spc_e = best_e;
    *spc_m = best_m;
}

static void IRAM_ATTR gdo0_isr_handler(void *arg)
{
    BaseType_t hp = pdFALSE;
    if (s_gdo0_sem) {
        xSemaphoreGiveFromISR(s_gdo0_sem, &hp);
    }
    if (hp) {
        portYIELD_FROM_ISR();
    }
}

static void push_rx_packet(const cc1101_rx_packet_t *pkt)
{
    if (xSemaphoreTake(s_hist_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_rx_hist[s_rx_hist_head] = *pkt;
        s_rx_hist_head = (s_rx_hist_head + 1) % RX_HISTORY_SIZE;
        if (s_rx_hist_count < RX_HISTORY_SIZE) {
            s_rx_hist_count++;
        }
        xSemaphoreGive(s_hist_mutex);
    }
    if (s_rx_cb) {
        s_rx_cb(pkt, s_rx_cb_arg);
    }
}

static void handle_rx_fifo_locked(void)
{
    uint8_t rxbytes = cc1101_read_status(CC1101_RXBYTES);
    if (rxbytes & 0x80) {
        /* RX FIFO overflow */
        cc1101_strobe(CC1101_SIDLE);
        cc1101_strobe(CC1101_SFRX);
        if (s_rx_active) {
            rf_switch_set_mode(CC1101_RF_RX);
            cc1101_strobe(CC1101_SRX);
        }
        return;
    }

    uint8_t nbytes = rxbytes & 0x7F;
    if (nbytes < 3) {
        if (nbytes > 0) {
            cc1101_strobe(CC1101_SIDLE);
            cc1101_strobe(CC1101_SFRX);
            if (s_rx_active) {
                rf_switch_set_mode(CC1101_RF_RX);
                cc1101_strobe(CC1101_SRX);
            }
        }
        return;
    }

    uint8_t payload_len = 0;
    if (s_cfg.variable_len) {
        payload_len = cc1101_read_reg(CC1101_FIFO);
        if (payload_len == 0 || payload_len > 61 || (uint8_t)(payload_len + 3) > nbytes) {
            cc1101_strobe(CC1101_SIDLE);
            cc1101_strobe(CC1101_SFRX);
            if (s_rx_active) {
                rf_switch_set_mode(CC1101_RF_RX);
                cc1101_strobe(CC1101_SRX);
            }
            return;
        }
    } else {
        payload_len = s_cfg.pkt_len;
        if (payload_len == 0 || payload_len > 61 || (uint8_t)(payload_len + 2) > nbytes) {
            cc1101_strobe(CC1101_SIDLE);
            cc1101_strobe(CC1101_SFRX);
            if (s_rx_active) {
                rf_switch_set_mode(CC1101_RF_RX);
                cc1101_strobe(CC1101_SRX);
            }
            return;
        }
    }

    cc1101_rx_packet_t pkt = { 0 };
    pkt.len = payload_len;
    cc1101_read_burst(CC1101_FIFO, pkt.data, payload_len);

    uint8_t status_bytes[2] = { 0 };
    cc1101_read_burst(CC1101_FIFO, status_bytes, 2);

    pkt.rssi_dbm = convert_rssi_dbm(status_bytes[0]);
    pkt.crc_ok = (status_bytes[1] & 0x80) != 0;
    pkt.lqi = status_bytes[1] & 0x7F;
    pkt.timestamp_ms = esp_timer_get_time() / 1000;
    pkt.seq = ++s_rx_seq;

    if (s_cfg.crc_en && !pkt.crc_ok) {
        s_rx_crc_err_count++;
        if (s_cfg.drop_crc_err) {
            uint8_t marc = cc1101_read_status(CC1101_MARCSTATE) & 0x1F;
            if (s_rx_active && marc != 13 /* RX */) {
                rf_switch_set_mode(CC1101_RF_RX);
                cc1101_strobe(CC1101_SRX);
            }
            return;
        }
    } else {
        s_rx_count++;
    }

    push_rx_packet(&pkt);

    /* Ensure we stay in RX if continuous RX is enabled */
    uint8_t marc = cc1101_read_status(CC1101_MARCSTATE) & 0x1F;
    if (s_rx_active && marc != 13 /* RX */) {
        rf_switch_set_mode(CC1101_RF_RX);
        cc1101_strobe(CC1101_SRX);
    }
}

static void cc1101_rx_task(void *arg)
{
    while (1) {
        if (xSemaphoreTake(s_gdo0_sem, pdMS_TO_TICKS(500)) == pdTRUE) {
            if (s_tx_in_progress) {
                continue;
            }
            if (xSemaphoreTake(s_spi_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                if (s_detected && !s_tx_in_progress) {
                    handle_rx_fifo_locked();
                }
                xSemaphoreGive(s_spi_mutex);
            }
        } else {
            /* Periodic check in case an RX packet was missed or overflowed */
            if (s_detected && s_rx_active && !s_tx_in_progress) {
                if (xSemaphoreTake(s_spi_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                    uint8_t rxbytes = cc1101_read_status(CC1101_RXBYTES);
                    if ((rxbytes & 0x7F) >= 3 || (rxbytes & 0x80)) {
                        handle_rx_fifo_locked();
                    }
                    xSemaphoreGive(s_spi_mutex);
                }
            }
        }
    }
}

void cc1101_get_default_config(cc1101_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->freq_mhz = 433.920f;
    cfg->modulation = CC1101_MOD_GFSK;
    cfg->datarate_kbps = 38.4f;
    cfg->deviation_khz = 20.0f;
    cfg->rx_bw_khz = 101.56f;
    cfg->channel = 0;
    cfg->ch_spacing_khz = 199.95f;
    cfg->sync_mode = CC1101_SYNC_16_16_CS;
    cfg->sync_word = 0xD391;
    cfg->variable_len = true;
    cfg->pkt_len = 61;
    cfg->crc_en = true;
    cfg->drop_crc_err = true;
    cfg->white_data = true;
    cfg->addr_chk = 0;
    cfg->dev_addr = 0x00;
    cfg->tx_power_dbm = 10;
    cfg->continuous_rx = true;
}

static esp_err_t apply_config_locked(const cc1101_config_t *cfg)
{
    cc1101_strobe(CC1101_SIDLE);
    cc1101_strobe(CC1101_SFRX);
    cc1101_strobe(CC1101_SFTX);

    /* GDO0: asserts when sync word sent/received, de-asserts at end of packet (0x06) */
    cc1101_write_reg(CC1101_IOCFG2, 0x29); /* CHIP_RDYn */
    cc1101_write_reg(CC1101_IOCFG0, 0x06);
    cc1101_write_reg(CC1101_FIFOTHR, 0x47);

    cc1101_write_reg(CC1101_SYNC1, (uint8_t)(cfg->sync_word >> 8));
    cc1101_write_reg(CC1101_SYNC0, (uint8_t)(cfg->sync_word & 0xFF));
    cc1101_write_reg(CC1101_PKTLEN, cfg->pkt_len > 61 ? 61 : (cfg->pkt_len == 0 ? 1 : cfg->pkt_len));

    /* PKTCTRL1: CRC_AUTOFLUSH (bit 3), APPEND_STATUS=1 (bit 2), ADR_CHK */
    uint8_t pktctrl1 = (1 << 2) | (cfg->addr_chk & 0x03);
    if (cfg->crc_en && cfg->drop_crc_err) {
        pktctrl1 |= (1 << 3);
    }
    cc1101_write_reg(CC1101_PKTCTRL1, pktctrl1);

    /* PKTCTRL0: WHITE_DATA, PKT_FORMAT=0 (normal FIFO), CRC_EN, LENGTH_CONFIG */
    uint8_t pktctrl0 = 0;
    if (cfg->white_data) pktctrl0 |= (1 << 6);
    if (cfg->crc_en)     pktctrl0 |= (1 << 2);
    if (cfg->variable_len) pktctrl0 |= 0x01;
    cc1101_write_reg(CC1101_PKTCTRL0, pktctrl0);

    cc1101_write_reg(CC1101_ADDR, cfg->dev_addr);
    cc1101_write_reg(CC1101_CHANNR, cfg->channel);

    /* IF frequency: 152.34 kHz (FSCTRL1 = 0x06) */
    cc1101_write_reg(CC1101_FSCTRL1, 0x06);
    cc1101_write_reg(CC1101_FSCTRL0, 0x00);

    /* Carrier frequency: FREQ = f_carrier * 2^16 / f_xosc */
    double freq_hz = (double)cfg->freq_mhz * 1e6;
    uint32_t freq_reg = (uint32_t)llround(freq_hz * 65536.0 / (double)CC1101_XOSC_FREQ_HZ);
    cc1101_write_reg(CC1101_FREQ2, (uint8_t)((freq_reg >> 16) & 0xFF));
    cc1101_write_reg(CC1101_FREQ1, (uint8_t)((freq_reg >> 8) & 0xFF));
    cc1101_write_reg(CC1101_FREQ0, (uint8_t)(freq_reg & 0xFF));

    /* MDMCFG4 & MDMCFG3: RX BW & Data rate */
    uint8_t chanbw_e = 0, chanbw_m = 0, drate_e = 0, drate_m = 0;
    calc_rxbw_regs(cfg->rx_bw_khz, &chanbw_e, &chanbw_m);
    calc_drate_regs(cfg->datarate_kbps, &drate_e, &drate_m);
    cc1101_write_reg(CC1101_MDMCFG4, (uint8_t)((chanbw_e << 6) | (chanbw_m << 4) | (drate_e & 0x0F)));
    cc1101_write_reg(CC1101_MDMCFG3, drate_m);

    /* MDMCFG2: Modulation & Sync mode */
    uint8_t mod_bits = (uint8_t)(cfg->modulation & 0x07);
    uint8_t mdmcfg2 = (uint8_t)((mod_bits << 4) | (cfg->sync_mode & 0x07));
    cc1101_write_reg(CC1101_MDMCFG2, mdmcfg2);

    /* MDMCFG1 & MDMCFG0: Preamble (4 bytes = 0x20) & Channel spacing */
    uint8_t spc_e = 0, spc_m = 0;
    calc_chanspc_regs(cfg->ch_spacing_khz, &spc_e, &spc_m);
    cc1101_write_reg(CC1101_MDMCFG1, (uint8_t)(0x20 | (spc_e & 0x03)));
    cc1101_write_reg(CC1101_MDMCFG0, spc_m);

    /* DEVIATN */
    uint8_t dev_e = 0, dev_m = 0;
    calc_dev_regs(cfg->deviation_khz, &dev_e, &dev_m);
    cc1101_write_reg(CC1101_DEVIATN, (uint8_t)((dev_e << 4) | dev_m));

    /* MCSM1: RXOFF_MODE = stay in RX (0x0C), TXOFF_MODE = IDLE (0x00) */
    cc1101_write_reg(CC1101_MCSM1, 0x3C);
    /* MCSM0: FS_AUTOCAL = From IDLE to RX/TX (0x10), PO_TIMEOUT = 2 (0x08) */
    cc1101_write_reg(CC1101_MCSM0, 0x18);

    /* FOCCFG, BSCFG, AGCCTRL, FREND */
    cc1101_write_reg(CC1101_FOCCFG, 0x16);
    cc1101_write_reg(CC1101_BSCFG, 0x6C);
    cc1101_write_reg(CC1101_AGCCTRL2, 0x43);
    cc1101_write_reg(CC1101_AGCCTRL1, 0x40);
    cc1101_write_reg(CC1101_AGCCTRL0, 0x91);
    cc1101_write_reg(CC1101_FREND1, 0x56);

    /* FREND0 & PATABLE (ASK/OOK uses index 0=0x00, index 1=PA) */
    uint8_t pa_byte = select_pa_byte(cfg->tx_power_dbm, cfg->freq_mhz);
    if (cfg->modulation == CC1101_MOD_ASK_OOK) {
        cc1101_write_reg(CC1101_FREND0, 0x11);
        uint8_t patable[8] = { 0x00, pa_byte, 0, 0, 0, 0, 0, 0 };
        cc1101_write_burst(CC1101_PATABLE, patable, 8);
    } else {
        cc1101_write_reg(CC1101_FREND0, 0x10);
        uint8_t patable[8] = { pa_byte, pa_byte, 0, 0, 0, 0, 0, 0 };
        cc1101_write_burst(CC1101_PATABLE, patable, 8);
    }

    /* Calibrate synthesizer */
    cc1101_strobe(CC1101_SCAL);
    vTaskDelay(pdMS_TO_TICKS(2));

    s_cfg = *cfg;
    s_rx_active = cfg->continuous_rx;

    if (s_rx_active) {
        rf_switch_set_mode(CC1101_RF_RX);
        cc1101_strobe(CC1101_SRX);
    } else {
        rf_switch_set_mode(CC1101_RF_IDLE);
    }

    return ESP_OK;
}

esp_err_t cc1101_init(const cc1101_config_t *initial_cfg)
{
    s_spi_mutex = xSemaphoreCreateMutex();
    s_hist_mutex = xSemaphoreCreateMutex();
    s_gdo0_sem = xSemaphoreCreateBinary();

    /* Configure RF Switch & PA control pins */
    gpio_config_t rf_io = {
        .pin_bit_mask = (1ULL << BOARD_PIN_RF_TX_EN) | (1ULL << BOARD_PIN_RF_RX_EN) | (1ULL << BOARD_PIN_CC1101_CSN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&rf_io));
    rf_switch_set_mode(CC1101_RF_IDLE);
    csn_high();

    /* Configure GDO0 interrupt (falling edge: end of packet) */
    gpio_config_t gdo_io = {
        .pin_bit_mask = (1ULL << BOARD_PIN_CC1101_GDO0),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&gdo_io));

    gpio_config_t gdo2_io = {
        .pin_bit_mask = (1ULL << BOARD_PIN_CC1101_GDO2),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&gdo2_io));

    /* Initialize SPI2_HOST */
    spi_bus_config_t buscfg = {
        .mosi_io_num = BOARD_PIN_CC1101_MOSI,
        .miso_io_num = BOARD_PIN_CC1101_MISO,
        .sclk_io_num = BOARD_PIN_CC1101_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 128,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t devcfg = {
        .clock_speed_hz = 4 * 1000 * 1000, /* 4 MHz safe for CC1101 */
        .mode = 0,
        .spics_io_num = -1, /* Manual CSN */
        .queue_size = 4,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &devcfg, &s_spi));

    gpio_install_isr_service(0);
    gpio_isr_handler_add(BOARD_PIN_CC1101_GDO0, gdo0_isr_handler, NULL);

    xSemaphoreTake(s_spi_mutex, portMAX_DELAY);
    cc1101_reset();
    s_partnum = cc1101_read_status(CC1101_PARTNUM);
    s_version = cc1101_read_status(CC1101_VERSION);
    s_detected = (s_version != 0x00 && s_version != 0xFF);
    ESP_LOGI(TAG, "CC1101 PARTNUM=0x%02X VERSION=0x%02X detected=%d", s_partnum, s_version, s_detected);

    cc1101_config_t cfg;
    if (initial_cfg) {
        cfg = *initial_cfg;
    } else {
        cc1101_get_default_config(&cfg);
    }

    if (s_detected) {
        apply_config_locked(&cfg);
    } else {
        s_cfg = cfg;
    }
    xSemaphoreGive(s_spi_mutex);

    xTaskCreate(cc1101_rx_task, "cc1101_rx", 4096, NULL, 10, &s_rx_task);
    return s_detected ? ESP_OK : ESP_ERR_NOT_FOUND;
}

esp_err_t cc1101_apply_config(const cc1101_config_t *cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_spi_mutex, portMAX_DELAY);
    esp_err_t err = s_detected ? apply_config_locked(cfg) : ESP_ERR_INVALID_STATE;
    if (!s_detected) {
        s_cfg = *cfg;
    }
    xSemaphoreGive(s_spi_mutex);
    return err;
}

void cc1101_get_config(cc1101_config_t *out_cfg)
{
    if (!out_cfg) return;
    xSemaphoreTake(s_spi_mutex, portMAX_DELAY);
    *out_cfg = s_cfg;
    xSemaphoreGive(s_spi_mutex);
}

esp_err_t cc1101_save_config_nvs(const cc1101_config_t *cfg)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, NVS_KEY_CFG, cfg, sizeof(*cfg));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t cc1101_load_config_nvs(cc1101_config_t *cfg)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &h);
    if (err != ESP_OK) return err;
    size_t sz = sizeof(*cfg);
    err = nvs_get_blob(h, NVS_KEY_CFG, cfg, &sz);
    nvs_close(h);
    if (err == ESP_OK && sz != sizeof(*cfg)) {
        return ESP_ERR_INVALID_SIZE;
    }
    return err;
}

esp_err_t cc1101_set_rx_enabled(bool enable)
{
    xSemaphoreTake(s_spi_mutex, portMAX_DELAY);
    s_rx_active = enable;
    s_cfg.continuous_rx = enable;
    if (s_detected) {
        cc1101_strobe(CC1101_SIDLE);
        cc1101_strobe(CC1101_SFRX);
        if (enable) {
            rf_switch_set_mode(CC1101_RF_RX);
            cc1101_strobe(CC1101_SRX);
        } else {
            rf_switch_set_mode(CC1101_RF_IDLE);
        }
    }
    xSemaphoreGive(s_spi_mutex);
    return ESP_OK;
}

esp_err_t cc1101_transmit(const uint8_t *data, size_t len)
{
    if (!data || len == 0 || len > 61) return ESP_ERR_INVALID_ARG;
    if (!s_detected) return ESP_ERR_INVALID_STATE;

    xSemaphoreTake(s_spi_mutex, portMAX_DELAY);
    s_tx_in_progress = true;

    cc1101_strobe(CC1101_SIDLE);
    cc1101_strobe(CC1101_SFTX);

    /* Write length byte if variable length mode */
    if (s_cfg.variable_len) {
        uint8_t pkt_buf[62];
        pkt_buf[0] = (uint8_t)len;
        memcpy(&pkt_buf[1], data, len);
        cc1101_write_burst(CC1101_FIFO, pkt_buf, len + 1);
    } else {
        uint8_t fixed_buf[61] = { 0 };
        size_t copy_len = len < s_cfg.pkt_len ? len : s_cfg.pkt_len;
        memcpy(fixed_buf, data, copy_len);
        cc1101_write_burst(CC1101_FIFO, fixed_buf, s_cfg.pkt_len);
    }

    /* Switch RF path to PA TX */
    rf_switch_set_mode(CC1101_RF_TX);
    esp_rom_delay_us(50);

    /* Clear any pending GDO0 sem */
    xSemaphoreTake(s_gdo0_sem, 0);
    cc1101_strobe(CC1101_STX);

    /* Wait for TX to finish (poll MARCSTATE or GDO0) */
    int64_t t0 = esp_timer_get_time();
    while ((esp_timer_get_time() - t0) < 500000) { /* 500ms timeout */
        uint8_t marc = cc1101_read_status(CC1101_MARCSTATE) & 0x1F;
        if (marc == 1 /* IDLE */) {
            break;
        }
        if (marc == 22 /* TXFIFO_UNDERFLOW */) {
            cc1101_strobe(CC1101_SFTX);
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }

    s_tx_count++;
    s_tx_in_progress = false;

    /* Return to RX if continuous_rx is enabled, else IDLE */
    if (s_rx_active) {
        rf_switch_set_mode(CC1101_RF_RX);
        cc1101_strobe(CC1101_SRX);
    } else {
        rf_switch_set_mode(CC1101_RF_IDLE);
    }

    xSemaphoreGive(s_spi_mutex);
    return ESP_OK;
}

esp_err_t cc1101_get_status(cc1101_status_t *out_status)
{
    if (!out_status) return ESP_ERR_INVALID_ARG;
    memset(out_status, 0, sizeof(*out_status));

    xSemaphoreTake(s_spi_mutex, portMAX_DELAY);
    out_status->detected = s_detected;
    out_status->partnum = s_partnum;
    out_status->version = s_version;
    out_status->rx_active = s_rx_active;
    out_status->rx_count = s_rx_count;
    out_status->tx_count = s_tx_count;
    out_status->rx_crc_err_count = s_rx_crc_err_count;

    if (s_detected) {
        out_status->marcstate = cc1101_read_status(CC1101_MARCSTATE) & 0x1F;
        uint8_t raw_rssi = cc1101_read_status(CC1101_RSSI);
        out_status->rssi_dbm = convert_rssi_dbm(raw_rssi);
    }
    xSemaphoreGive(s_spi_mutex);
    return ESP_OK;
}

void cc1101_register_rx_callback(cc1101_rx_cb_t cb, void *arg)
{
    s_rx_cb = cb;
    s_rx_cb_arg = arg;
}

size_t cc1101_get_rx_history(cc1101_rx_packet_t *out_buf, size_t max_items, uint32_t since_seq)
{
    if (!out_buf || max_items == 0) return 0;
    size_t copied = 0;

    if (xSemaphoreTake(s_hist_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        size_t start = (s_rx_hist_head + RX_HISTORY_SIZE - s_rx_hist_count) % RX_HISTORY_SIZE;
        for (size_t i = 0; i < s_rx_hist_count && copied < max_items; i++) {
            size_t idx = (start + i) % RX_HISTORY_SIZE;
            if (s_rx_hist[idx].seq > since_seq) {
                out_buf[copied++] = s_rx_hist[idx];
            }
        }
        xSemaphoreGive(s_hist_mutex);
    }
    return copied;
}

void cc1101_clear_rx_history(void)
{
    if (xSemaphoreTake(s_hist_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_rx_hist_head = 0;
        s_rx_hist_count = 0;
        xSemaphoreGive(s_hist_mutex);
    }
}
