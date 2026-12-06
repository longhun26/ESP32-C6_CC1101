# ESP32-C6 CC1101 + PA Web RF Console

基于 **ESP32-C6-MINI-1-N4** 与 **CC1101 + 2SK3078A PA**（[Schematic_ESP32-C6_CC1101_2026-12-04.pdf](Schematic_ESP32-C6_CC1101_2026-12-04.pdf)）开发的 **ESP-IDF v5.5.4** 固件，提供网页控制台实时配置 CC1101 射频参数并进行无线收发。

## 网页控制台界面

![Web UI Console](docs/web_ui.png)

## 硬件引脚映射

| 功能 | ESP32-C6 GPIO | 说明 |
| :--- | :---: | :--- |
| CC1101 MISO | `GPIO2` | SPI2 MISO |
| CC1101 SCK | `GPIO6` | SPI2 SCLK |
| CC1101 MOSI | `GPIO7` | SPI2 MOSI |
| CC1101 CSN | `GPIO18` | SPI2 片选（软件控制） |
| CC1101 GDO0 | `GPIO0` | 数据包收发中断 |
| CC1101 GDO2 | `GPIO3` | 状态引脚 |
| RF `TX_EN` | `GPIO20` | AS179-92LF 开关 + 2SK3078A PA 发射使能 |
| RF `RX_EN` | `GPIO1` | AS179-92LF 接收通道使能 |
| `LED1_DI` | `GPIO19` | SK6805D-EC3227 RGB 状态灯（RMT 驱动） |
| `Button` | `GPIO9` | 短按发 `PING_CC1101`，长按 ≥3s 清除 Wi-Fi STA 凭据 |

## 主要功能

- **网页射频参数配置**：中心频率（300–348 / 387–464 / 779–928 MHz，26 MHz 晶振）、调制方式（2-FSK / GFSK / ASK-OOK / 4-FSK / MSK）、波特率、频偏、RX 带宽、信道与间隔、同步字模式/同步字、可变/固定包长、CRC、CRC 错误包过滤、数据白化、地址过滤、TX 功率（`-30` ~ `+10 dBm`），支持 NVS 掉电保存与常用频段预设。
- **无线收发控制**：支持 ASCII/UTF-8 文本与 HEX 十六进制发送、重复发送与间隔设置；实时接收日志显示 RSSI（dBm）、LQI、CRC 状态及 HEX/ASCII 内容。
- **Wi-Fi AP+STA 共存**：默认开启热点 `ESP32C6-CC1101-XXXX`（`http://192.168.4.1`），可在网页配置连接路由器 Wi-Fi（STA）。

## 编译与烧录

需要 **ESP-IDF v5.5.4** 环境：

```bash
idf.py set-target esp32c6
idf.py build
idf.py -p COMx flash monitor
```
