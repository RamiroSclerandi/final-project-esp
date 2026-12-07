#pragma once

// Pin map for the Seeed XIAO ESP32-S3 (env:xiao_esp32s3). Picked by the
// -Iboards/xiao_esp32s3 build flag, so shared code includes "BoardPins.h"
// without naming the board. A pin set to -1 means the firmware supports that
// peripheral on this board but it has no pin for it. Peripherals the board
// cannot carry at all (RS-485, SD for now) are left undefined, and the code
// that uses them is not built for this board.
//
// Reserved, not assigned here:
//   GPIO 1, 2, 3, 4, 43 (D0-D3, D6): W5500 Ethernet (SCK, MISO, MOSI, CS, RST),
//                                     run without INT, in polling mode.
//   GPIO 44 (D7):                     kept free for a future SD card CS.
//   GPIO 7, 8, 9, 38-42:              SX1262 LoRa radio.

// Pins used to live in include/config.h. A stale copy there would silently
// win over this file, so refuse to build until it is removed.
#if defined(I2C_SDA_PIN) || defined(I2C_SCL_PIN) || defined(DHT_DATA_PIN) ||                       \
    defined(RS485_DE_PIN) || defined(SD_CS_PIN) || defined(SD_MOSI_PIN) || defined(SD_MISO_PIN) || \
    defined(SD_SCK_PIN)
#error "Remove the *_PIN defines from include/config.h: pins now live in boards/<board>/BoardPins.h"
#endif

#if DL_ENABLE_MODBUS
#error "This board wires no RS-485 transceiver: build it with -DDL_ENABLE_MODBUS=0."
#endif

#define BOARD_NAME "xiao_esp32s3"

// I2C bus on D4/D5, shared by the BMP280 and any other I2C device.
#define I2C_SDA_PIN 5
#define I2C_SCL_PIN 6

// No free pin for a DHT22 once the W5500 and the radio are wired.
#define DHT_DATA_PIN -1
