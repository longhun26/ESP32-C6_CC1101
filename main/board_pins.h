#pragma once

#include "driver/gpio.h"

/*
 * Pin mapping from Schematic_ESP32-C6_CC1101_2026-12-04.pdf (ESP32-C6-MINI-1-N4)
 */
#define BOARD_PIN_CC1101_MISO   GPIO_NUM_2
#define BOARD_PIN_CC1101_SCK    GPIO_NUM_6
#define BOARD_PIN_CC1101_MOSI   GPIO_NUM_7
#define BOARD_PIN_CC1101_CSN    GPIO_NUM_18
#define BOARD_PIN_CC1101_GDO0   GPIO_NUM_0
#define BOARD_PIN_CC1101_GDO2   GPIO_NUM_3

/* RF Switch (AS179-92LF U2/U4) & PA (2SK3078A Q2) control */
#define BOARD_PIN_RF_TX_EN      GPIO_NUM_20
#define BOARD_PIN_RF_RX_EN      GPIO_NUM_1

/* Addressable RGB LED (SK6805D-EC3227) & User Button */
#define BOARD_PIN_LED_DI        GPIO_NUM_19
#define BOARD_PIN_BUTTON        GPIO_NUM_9

/* Crystal oscillator on CC1101 (NDK AT-41CD2) */
#define CC1101_XOSC_FREQ_HZ     26000000UL
