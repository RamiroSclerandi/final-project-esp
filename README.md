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

- Publica el BMP280 y el medidor EMpro por WiFi/MQTT, con I2C en D4 (GPIO 5) / D5 (GPIO 6).
- Sin tarjeta SD: no hay historial en SD (el resto del pipeline, incluido el buffer
  LittleFS, funciona igual).
- Sin DHT22: si la configuración lo tiene habilitado, se avisa por serie y se omite.
- Pines reservados, no usar: GPIO 1, 2, 3, 4 y 43 (W5500), GPIO 44 / D7 (futuro CS de la SD)
  y GPIO 7, 8, 9 y 38-42 (radio SX1262).
- El menú de provisioning sale por el USB nativo (`ARDUINO_USB_CDC_ON_BOOT=1`).

### Medidor EMpro por Modbus TCP (XIAO + W5500)

El EMpro se lee por Modbus TCP a través de un módulo W5500 (Ethernet por SPI). El W5500 solo
habla con el medidor: **MQTT sigue saliendo por WiFi**, que es la ruta por defecto.

| W5500 | XIAO | GPIO |
|-------|------|------|
| SCK | D0 | 1 |
| MISO | D1 | 2 |
| MOSI | D2 | 3 |
| CS | D3 | 4 |
| RST | D6 | 43 |
| INT | sin conectar (modo polling) | — |
| 3V3 / GND | 3V3 / GND | — |

En el menú de setup (solo aparecen en la XIAO):

- `4) Medidor Modbus`: activarlo.
- `d) Medidor IP` y `e) Medidor puerto` (por defecto 502): dirección del EMpro.
- `f) W5500 IP fija`, `g) W5500 mascara`, `h) W5500 gateway`: opcionales. Vacío = DHCP;
  `-` borra el valor. Una IP fija exige máscara (el menú la pide); el gateway puede quedar
  vacío si el medidor está en la misma red.

Cada lectura publica 12 canales (`src/sensors/meters/EmproMap.cpp`): tensiones L-N y L-L,
corrientes, frecuencia, potencia activa total (kW) y energía activa importada (kWh). Si el
medidor no responde, sus canales salen con `ok: false` y sin valor, nunca en 0.

En la esp32dev no hay enlace Modbus: compilarla con `DL_ENABLE_MODBUS=1` falla a propósito.
