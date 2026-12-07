#pragma once

// Pin map for the ESP32 DevKit (env:esp32dev). Picked by the -Iboards/esp32dev
// build flag, so shared code includes "BoardPins.h" without naming the board.
// A pin set to -1 means the firmware supports that peripheral on this board but
// it has no pin for it. Peripherals the board cannot carry at all are left
// undefined, and the code that uses them is not built for this board.

// Pins used to live in include/config.h. A stale copy there would silently
// win over this file, so refuse to build until it is removed.
#if defined(I2C_SDA_PIN) || defined(I2C_SCL_PIN) || defined(DHT_DATA_PIN) ||                       \
    defined(RS485_DE_PIN) || defined(SD_CS_PIN) || defined(SD_MOSI_PIN) || defined(SD_MISO_PIN) || \
    defined(SD_SCK_PIN)
#error "Remove the *_PIN defines from include/config.h: pins now live in boards/<board>/BoardPins.h"
#endif

#define BOARD_NAME "esp32dev"

// I2C bus, shared by the BMP280 and any other I2C device.
#define I2C_SDA_PIN 21
#define I2C_SCL_PIN 22

#define DHT_DATA_PIN 4

// RS-485 DE/RE for the Modbus meter (Serial2: RX=16, TX=17).
// Not GPIO 5: it toggles during boot (strapping pin) and is the SD card CS.
#define RS485_DE_PIN 25

// SD card on VSPI, the wiring proven in experiments/sd_test.
#define SD_CS_PIN 5
#define SD_MOSI_PIN 23
#define SD_MISO_PIN 19
#define SD_SCK_PIN 18

// Sharing a pin would silently corrupt both the RS-485 bus and the SD card.
#if RS485_DE_PIN == SD_CS_PIN || RS485_DE_PIN == SD_SCK_PIN || RS485_DE_PIN == SD_MISO_PIN ||      \
    RS485_DE_PIN == SD_MOSI_PIN
#error "RS485_DE_PIN collides with an SD card pin: move RS485_DE_PIN (default 25)."
#endif
