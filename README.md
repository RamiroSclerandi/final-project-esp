# Datalogger ESP32 — Firmware

La arquitectura completa está en [docs/firmware_arquitectura_tecnica.md](docs/firmware_arquitectura_tecnica.md).

## Selección de placa

El mismo firmware compila para dos placas; cada una tiene su entorno de PlatformIO:

| Placa | Entorno | Comando |
|-------|---------|---------|
| ESP32 DevKit | `esp32dev` (espressif32 6.13.0, Arduino-ESP32 2.0.17) | `pio run -e esp32dev` |
| Seeed XIAO ESP32-S3 | `xiao_esp32s3` (espressif32 8.0.0, Arduino-ESP32 3.3.12) | `pio run -e xiao_esp32s3` |

- Los pines de cada placa viven en `boards/<placa>/BoardPins.h`, no en `include/config.h`.
  Si un `config.h` local todavía define `I2C_SDA_PIN`, `I2C_SCL_PIN`, `DHT_DATA_PIN`,
  `RS485_DE_PIN` o `SD_*_PIN`, el build falla a propósito: hay que borrarlos de `config.h`.
- Lo que cambia entre placas más allá de los pines (por ejemplo, si hay tarjeta SD) está en
  `src/board/<Placa>.cpp`.

### Límites de la XIAO ESP32-S3

- Publica el BMP280 por WiFi/MQTT, con I2C en D4 (GPIO 5) / D5 (GPIO 6).
- Sin tarjeta SD: no hay historial en SD (el resto del pipeline, incluido el buffer
  LittleFS, funciona igual).
- Sin DHT22 ni RS-485/Modbus: si la configuración tiene el DHT22 habilitado, se avisa por
  serie y se omite.
- Pines reservados, no usar: GPIO 1, 2, 3, 4 y 43 (W5500), GPIO 44 / D7 (futuro CS de la SD)
  y GPIO 7, 8, 9 y 38-42 (radio SX1262).
- El menú de provisioning sale por el USB nativo (`ARDUINO_USB_CDC_ON_BOOT=1`).
