#pragma once

// Pin map for the Seeed XIAO ESP32-S3 (env:xiao_esp32s3). Picked by the
// -Iboards/xiao_esp32s3 build flag, so shared code includes "BoardPins.h"
// without naming the board. A pin set to -1 means the firmware supports that
// peripheral on this board but it has no pin for it. Peripherals the board
// cannot carry at all (SD for now) are left undefined, and the code that uses
// them is not built for this board.
//
// Reserved, not assigned here:
//   GPIO 44 (D7):           kept free for a future SD card CS (the W5500 runs
//                           without INT so it does not need this pin).
//   GPIO 7, 8, 9, 38-42:    SX1262 LoRa radio (see LORA_* below).

// Pins used to live in include/config.h. A stale copy there would silently
// win over this file, so refuse to build until it is removed.
#if defined(I2C_SDA_PIN) || defined(I2C_SCL_PIN) || defined(DHT_DATA_PIN) ||                       \
    defined(RS485_DE_PIN) || defined(SD_CS_PIN) || defined(SD_MOSI_PIN) || defined(SD_MISO_PIN) || \
    defined(SD_SCK_PIN)
#error "Remove the *_PIN defines from include/config.h: pins now live in boards/<board>/BoardPins.h"
#endif

#define BOARD_NAME "xiao_esp32s3"

// I2C bus on D4/D5, shared by the BMP280 and any other I2C device.
#define I2C_SDA_PIN 5
#define I2C_SCL_PIN 6

// No free pin for a DHT22 once the W5500 and the radio are wired.
#define DHT_DATA_PIN -1

// W5500 Ethernet on SPI3 (D0-D3, D6), the wiring proven in experiments/w5500_test.
// It reaches the EMpro over Modbus TCP; MQTT still leaves over WiFi.
#define ETH_SCK_PIN 1
#define ETH_MISO_PIN 2
#define ETH_MOSI_PIN 3
#define ETH_CS_PIN 4
#define ETH_RST_PIN 43
#define ETH_INT_PIN -1 // polling mode

// SX1262 on the kit's board-to-board connector, on the default SPI bus. Same
// pins as the faculty's reference node.
#define LORA_SCK_PIN 7
#define LORA_MISO_PIN 8
#define LORA_MOSI_PIN 9
#define LORA_NSS_PIN 41
#define LORA_DIO1_PIN 39
#define LORA_RST_PIN 42
#define LORA_BUSY_PIN 40
#define LORA_ANT_SW_PIN 38 // enables the antenna path; must be HIGH
