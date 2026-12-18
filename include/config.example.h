#pragma once

// =============================================================================
// TEMPLATE — Copy this file to config.h and fill in your values.
// config.h is listed in .gitignore and must never be committed.
// =============================================================================

// --- WiFi ---------------------------------------------------------------
#define WIFI_SSID "YOUR_WIFI_SSID"
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"

// --- MQTT broker (EMQX Cloud Serverless) ---------------------------------
#define MQTT_HOST "YOUR_DEPLOYMENT.aka.us-east-1.emqxsl.com"
#define MQTT_PORT 8883
#define MQTT_USER "YOUR_MQTT_USER"
#define MQTT_PASSWORD "YOUR_MQTT_PASSWORD"

// --- Device identity ---------------------------------------------------
// No se configura: se deriva de la MAC de efuse (DeviceInfo::deviceId()), de
// modo que el mismo binario en otra placa ya es otro dispositivo.
//
// --- MQTT topics -------------------------------------------------------
// Tampoco se configuran: se construyen en runtime como
//   dl/v1/<MAC>/data  |  /status  |  /config

// --- Pins ----------------------------------------------------------------
// Not configured here: each board defines its own in boards/<board>/BoardPins.h
// (I2C, DHT22, SD card, Ethernet). Defining them here fails the build.

// --- Sampling ----------------------------------------------------------
// Solo se usa en el PRIMER arranque, para sembrar NVS. Despues manda el setup.
// Debe coincidir con DeviceConfig.cpp (5000); un config.h local con otro valor
// (p. ej. 15000) solo cambia la siembra inicial, no la configuracion ya guardada.
#define DEFAULT_SAMPLING_INTERVAL_MS 5000 // 5 segundos
