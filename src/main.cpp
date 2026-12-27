#include <Arduino.h>
#include <Wire.h>
#include <atomic>
#include <esp_task_wdt.h>

#include "config.h"
#include "certificates.h"
// After config.h on purpose: BoardPins.h rejects pin macros a stale config.h still defines.
#include "BoardPins.h"

#include "board/Board.h"
#include "config/DeviceConfig.h"
#include "config/Provisioning.h"
#include "core/ConfigLimits.h"
#include "core/DeviceInfo.h"
#include "core/EmissionLedger.h"
#include "core/EmissionOutcome.h"
#include "core/MeasurementAccumulator.h"
#include "core/ModbusAvailability.h"
#include "core/ModbusBuildFlag.h"
#include "core/OfflineRestart.h"
#include "core/SamplingDelay.h"
#include "core/SensorWiring.h"
#include "core/TransmitSchedule.h"
#include "core/Watchdog.h"
#include "core/WatchdogConfig.h"
#include "codec/CompactBinaryCodec.h"
#include "codec/JsonCodec.h"
#include "sensors/SensorRegistry.h"
#include "sensors/BMP280Sensor.h"
#include "sensors/DHT22Sensor.h"
#include "sensors/ModbusEnergyMeter.h"
#include "sensors/meters/EmproMap.h"
#include "storage/HexRecordBuffer.h"
#include "storage/HistoryNaming.h"
#include "storage/LittleFsBuffer.h"
#include "storage/IHistoryLog.h"
#include "transport/WiFiMqttTransport.h"
#include "transport/LoRaWANTransport.h"
#include "transport/MqttLimits.h"
#include "MQTTManager.h"

struct SensorReading
{
    // The largest message the transport accepts, plus its terminator.
    char payload[MqttLimits::MAX_PAYLOAD_BYTES + 1];
    // Carried explicitly: a binary payload may contain zero bytes.
    uint16_t length;
};

// ~2.5 KB per slot since the EMpro channels were added: 5 slots (was 10 x 1 KB)
// still cover a short MQTT reconnect, and the local buffer takes over beyond it.
static constexpr UBaseType_t DATA_QUEUE_DEPTH = 5;

// One encoded line bound for the SD history, with what is needed to name its
// file the way the line itself is timestamped.
struct HistoryRecord
{
    uint32_t epochSeconds;
    uint32_t bootCount;
    bool isClockSynced;
    uint16_t length;
    char line[sizeof(SensorReading::payload)];
};

// ~2.5 KB per slot. SD writes average ~5 ms (peaks ~37 ms) against one record
// per transmit interval, so a few slots already absorb any stall; more is RAM
// wasted on a backup path.
static constexpr UBaseType_t HISTORY_QUEUE_DEPTH = 4;
static constexpr uint32_t HISTORY_DROP_LOG_INTERVAL_MS = 60UL * 1000UL;

// ---------------------------------------------------------------------------
// Sensors
//
// Adding a sensor means writing its two files, adding one registry.add() below
// and one entry in the provisioning menu. Which of them are actually polled is
// a runtime decision, so the same binary runs on a board with only a BMP280 and
// on a fully populated one without reporting channels for absent hardware.
// ---------------------------------------------------------------------------
static BMP280Sensor bmpSensor(Wire, 0x76);
// The DHT22 and the energy meter are built lazily in their register*() functions,
// only when the board can carry them.

static SensorRegistry registry;
static MeasurementAccumulator accumulator;

// ---------------------------------------------------------------------------
// Global objects
// ---------------------------------------------------------------------------
static DeviceConfig deviceConfig;
static JsonCodec jsonCodec;
static CompactBinaryCodec compactCodec;
static LittleFsBuffer localBuffer;
// Binary records go through hex, so the newline-framed buffer keeps one record per line.
static HexRecordBuffer hexBuffer(localBuffer, LoRaWANTransport::MAX_UPLINK_BYTES);

// Picked with the transport in setup(): JSON over WiFi, the compact binary over LoRaWAN.
static IPayloadCodec *codec = &jsonCodec;
static ILocalBuffer *outbox = &localBuffer;
static bool isBinaryPayload = false;

static MQTTManager mqttManager(ROOT_CA_CERT);
static WiFiMqttTransport wifiTransport(mqttManager);
static LoRaWANTransport loraTransport;

// Selected during provisioning; every stage below talks to the interface only.
static ITransport *transport = nullptr;

static QueueHandle_t dataQueue;
// Stays nullptr on a board without an SD card: there is no history to feed.
static QueueHandle_t historyQueue = nullptr;
static std::atomic<uint32_t> samplingInterval;
static std::atomic<uint32_t> transmitInterval;
static uint32_t bootCount = 0;
// Set by networkTask while it runs the setup menu; sensorTask stops sampling meanwhile.
static std::atomic<bool> isMenuOpen{false};

// Owns seq/meta.lost/pendingResetReason (G-10). Single writer (sensorTask),
// so it needs no synchronization — see include/core/EmissionLedger.h.
static EmissionLedger emissionLedger;

// ---------------------------------------------------------------------------
// Fills the node telemetry that travels alongside the readings.
//
// Reads the ledger without consuming it: seq/pendingResetReason are only
// advanced/cleared by emissionLedger.recordSendAttempt(), once this reading
// is actually handed to transport/buffer (G-10). A payload that never gets
// that far (encode failure, oversize, queue-full-and-buffer-fail) is
// discarded before its meta is ever used, so seq stays gap-free and the
// reset reason is still reported on the next attempt.
// ---------------------------------------------------------------------------
static PayloadMeta buildMeta()
{
    PayloadMeta meta;
    meta.rssi = transport != nullptr ? transport->linkQuality() : 0;
    meta.sequence = emissionLedger.sequence();
    meta.bootCount = bootCount;
    meta.lostCount = emissionLedger.lostCount();

    meta.resetReason = emissionLedger.pendingResetReason();

    meta.storeKind = outbox->kind();
    meta.storeUsedPct = outbox->usedPercent();
    meta.storePending = outbox->pendingCount();
    meta.storeDropped = outbox->droppedCount();

    return meta;
}

// ---------------------------------------------------------------------------
// Hands an encoded line to the SD history without ever waiting: acquisition
// must not slow down because the card is slow, absent or full. A full queue
// costs the history copy only; the reading still goes to transport/buffer.
// ---------------------------------------------------------------------------
static void enqueueHistory(const SensorReading &reading, size_t length)
{
    if (historyQueue == nullptr)
    {
        return;
    }

    static HistoryRecord record; // single caller (sensorTask); keeps ~2.5 KB off its stack
    // Flag first: if the clock syncs in between, a pre-sync epoch must not be
    // filed as a dated day (it would land in 1970-01-01).
    record.isClockSynced = DeviceInfo::isClockSynced();
    record.epochSeconds = DeviceInfo::epochNow();
    record.bootCount = bootCount;
    if (isBinaryPayload && length * 2 > sizeof(record.line))
    {
        return; // Cannot happen with a LoRaWAN-sized payload; never overrun the line.
    }
    if (isBinaryPayload)
    {
        // The history is line-based text, like the local buffer.
        static constexpr char HEX_DIGITS[] = "0123456789ABCDEF";
        for (size_t i = 0; i < length; i++)
        {
            const uint8_t byte = (uint8_t)reading.payload[i];
            record.line[2 * i] = HEX_DIGITS[byte >> 4];
            record.line[2 * i + 1] = HEX_DIGITS[byte & 0x0F];
        }
        record.length = (uint16_t)(length * 2);
    }
    else
    {
        record.length = (uint16_t)length;
        memcpy(record.line, reading.payload, length);
    }

    if (xQueueSend(historyQueue, &record, 0) == pdTRUE)
    {
        return;
    }

    static uint32_t dropped = 0;
    static uint32_t lastDropLogMs = 0;
    dropped++;
    if (dropped == 1 || millis() - lastDropLogMs >= HISTORY_DROP_LOG_INTERVAL_MS)
    {
        lastDropLogMs = millis();
        Serial.printf("[SD] Cola del historial llena — %lu lineas sin guardar en la SD.\n",
                      (unsigned long)dropped);
    }
}

// ---------------------------------------------------------------------------
// historyTask — Core 1, lowest application priority
//
// Owns the SD card. Kept off core 0 so SD write peaks (~37 ms of SPI polling)
// never compete with sampling or the WiFi stack there. Not on the watchdog:
// a hung card must cost the backup, not reboot the node.
// pvParameters is the board's IHistoryLog (never nullptr here).
// ---------------------------------------------------------------------------
static void historyTask(void *pvParameters)
{
    IHistoryLog &historyLog = *static_cast<IHistoryLog *>(pvParameters);
    static HistoryRecord record;
    char path[HistoryNaming::PATH_BUFFER_SIZE];

    historyLog.begin();
    while (true)
    {
        if (xQueueReceive(historyQueue, &record, portMAX_DELAY) != pdTRUE)
        {
            continue;
        }
        if (!HistoryNaming::formatHistoryPath(record.isClockSynced, record.epochSeconds,
                                              record.bootCount, path, sizeof(path)))
        {
            continue;
        }
        // While the card is out, append() fails fast between mount retries.
        historyLog.append(path, record.line, record.length);
    }
}

// ---------------------------------------------------------------------------
// Sleeps one sampling interval in watchdog-sized chunks. The interval is
// re-read per chunk so a remote change applies within the current wait.
//
// While the first send is still pending, the wait is capped to the first-send
// timeout: otherwise a long samplingInterval would delay it well past that
// timeout, since the transmit gate is only re-checked once the wait returns.
// ---------------------------------------------------------------------------
static void waitForNextSample(bool firstSendPending)
{
    const uint32_t waitStart = millis();
    while (true)
    {
        esp_task_wdt_reset();
        const uint32_t effectiveInterval =
            SamplingDelay::effectiveIntervalMs(samplingInterval.load(), firstSendPending,
                                               TransmitSchedule::FIRST_SEND_SYNC_TIMEOUT_MS);
        const uint32_t chunk = SamplingDelay::nextChunkMs(millis() - waitStart, effectiveInterval,
                                                          SamplingDelay::WDT_SLICE_MS);
        if (chunk == 0)
        {
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(chunk));
    }
}

// ---------------------------------------------------------------------------
// sensorTask — Core 0
//
// Samples every registered sensor at the sampling interval and emits one
// message per transmit interval. When the two intervals are equal every sample
// is sent raw; when they differ the samples in between are folded into mean,
// min, max and count, because a transport that allows only a few messages per
// day cannot carry them individually.
// ---------------------------------------------------------------------------
static void sensorTask(void *pvParameters)
{
    esp_task_wdt_add(nullptr);

    accumulator.reset(registry);
    const uint32_t taskStart = millis();
    uint32_t lastTransmit = taskStart;
    bool first = true;

    while (true)
    {
        esp_task_wdt_reset();
        if (isMenuOpen.load())
        {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        registry.readAll();
        accumulator.accumulate(registry);

        const uint32_t now = millis();
        const bool isDue =
            first
                ? TransmitSchedule::isFirstSendAllowed(DeviceInfo::isClockSynced(), now, taskStart)
                : TransmitSchedule::isDue(now, lastTransmit, transmitInterval.load(),
                                          samplingInterval.load());
        if (isDue)
        {
            first = false;
            lastTransmit = now;

            const PayloadMeta meta = buildMeta();

            // Static: 2.5 KB would crowd the 8 KB task stack. Single caller (this task).
            static SensorReading reading;
            const size_t written = codec->encode(accumulator, meta, (uint8_t *)reading.payload,
                                                 sizeof(reading.payload));

            // The window is closed regardless of the outcome, so a failed
            // encode cannot let stale samples leak into the next message.
            accumulator.reset(registry);
            reading.length = (uint16_t)written;

            if (written > 0)
            {
                // encode() filled reading.payload; cppcheck loses it through the cast.
                // cppcheck-suppress uninitvar
                enqueueHistory(reading, written);
            }

            EmissionOutcome::SendAttempt attempt;
            if (written == 0)
            {
                attempt = EmissionOutcome::SendAttempt::EncodeFailed;
            }
            else if (transport != nullptr && written > transport->maxPayloadSize())
            {
                attempt = EmissionOutcome::SendAttempt::OversizeForTransport;
            }
            else if (xQueueSend(dataQueue, &reading, pdMS_TO_TICKS(100)) == pdTRUE)
            {
                attempt = EmissionOutcome::SendAttempt::QueuedOk;
            }
            else if (transport->canReplayBacklog() &&
                     outbox->append((const uint8_t *)reading.payload, written))
            {
                attempt = EmissionOutcome::SendAttempt::BufferedOk;
            }
            else
            {
                attempt = EmissionOutcome::SendAttempt::QueueFullAndBufferFailed;
            }

            // seq/pendingResetReason advance only on an actual emission;
            // anything else is a pre-emission device-side loss (meta.lost).
            emissionLedger.recordSendAttempt(attempt);

            switch (attempt)
            {
            case EmissionOutcome::SendAttempt::EncodeFailed:
                Serial.println("[Sensor] El payload no entra en el buffer — descartado.");
                break;
            case EmissionOutcome::SendAttempt::OversizeForTransport:
                Serial.printf("[Sensor] Payload de %u B supera el limite de %s (%u B).\n",
                              (unsigned)written, transport->name(),
                              (unsigned)transport->maxPayloadSize());
                break;
            case EmissionOutcome::SendAttempt::BufferedOk:
                // The link is down and the in-RAM queue is full; persisting
                // here is what keeps the reading instead of dropping it.
                Serial.printf("[Sensor] Cola llena — guardado local (%lu pendientes).\n",
                              (unsigned long)outbox->pendingCount());
                break;
            case EmissionOutcome::SendAttempt::QueueFullAndBufferFailed:
                Serial.println("[Sensor] Cola llena y sin respaldo — lectura PERDIDA.");
                break;
            case EmissionOutcome::SendAttempt::QueuedOk:
                break;
            }
        }

        waitForNextSample(first);
    }
}

// ---------------------------------------------------------------------------
// Sends one buffered record, oldest first.
//
// Rate-limited to one record per iteration on purpose: a node that was offline
// for days has thousands of pending records, and draining them at full speed
// would starve the live measurements — exactly backwards.
// ---------------------------------------------------------------------------
static void replayOneBufferedRecord()
{
    static uint8_t record[sizeof(SensorReading::payload)];

    const size_t length = outbox->peekOldest(record, sizeof(record));
    if (length == 0)
    {
        return;
    }

    if (transport->send(record, length))
    {
        // Removed only after a confirmed send. If the removal is lost to a
        // reset the record is sent twice, which the database deduplicates on
        // (sensor_id, timestamp) — the safe direction to fail in.
        outbox->dropOldest();
    }
}

// ---------------------------------------------------------------------------
// Opens the setup menu on a running node, then restarts so every stage starts
// from the new configuration.
// ---------------------------------------------------------------------------
static void openMenuAndRestart()
{
    isMenuOpen.store(true);
    // The menu waits for a person, far longer than the watchdog allows.
    esp_task_wdt_delete(nullptr);
    Provisioning::runMenu(deviceConfig);
    Serial.println("[Setup] Reiniciando para aplicar la configuracion...");
    delay(500);
    ESP.restart();
}

// ---------------------------------------------------------------------------
// networkTask — Core 1
// ---------------------------------------------------------------------------
static void networkTask(void *pvParameters)
{
    esp_task_wdt_add(nullptr);

    while (true)
    {
        esp_task_wdt_reset();
        if (Provisioning::isMenuRequested())
        {
            openMenuAndRestart();
        }

        transport->poll();
        Board::logNetworkState();
        // LoRaWAN carries no IP traffic, so there is no NTP server to reach.
        DeviceInfo::serviceTimeSync(!isBinaryPayload && transport->isReady());

        // Static: 2.5 KB would crowd the 8 KB stack the TLS client also needs.
        static SensorReading reading;
        if (xQueueReceive(dataQueue, &reading, pdMS_TO_TICKS(100)) == pdTRUE)
        {
            const size_t length = reading.length;

            if (transport->send((const uint8_t *)reading.payload, length))
            {
                if (isBinaryPayload)
                {
                    Serial.printf("[%s] Enviado: %u B\n", transport->name(), (unsigned)length);
                }
                else
                {
                    Serial.printf("[%s] Enviado: %.*s\n", transport->name(), (int)length,
                                  reading.payload);
                }
            }
            else if (!transport->canReplayBacklog() ||
                     !outbox->append((const uint8_t *)reading.payload, length))
            {
                // Post-emission double failure: seq was already stamped for
                // this reading, so this shows up downstream as a seq gap.
                // The loss itself belongs in meta.store.drop, not meta.lost
                // — the record is gone from local storage the same way an
                // eviction is, not a pre-emission device drop (G-10).
                outbox->recordEmittedLoss();
                Serial.printf("[%s] Envio fallido y sin respaldo — PERDIDO.\n",
                              transport->name());
            }
        }
        else if (transport->canReplayBacklog() && transport->isReady() && outbox->hasPending())
        {
            // Nothing live to send: use the idle slot to drain the backlog.
            replayOneBufferedRecord();
        }

        if (OfflineRestart::isDue(transport->millisOffline()))
        {
            Serial.println("[Network] Sin conexion prolongada. Reiniciando...");
            delay(200);
            ESP.restart();
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

// ---------------------------------------------------------------------------
// Registers the DHT22 when it is marked installed and the board wires a data
// pin for it. Built lazily so a board without that pin (DHT_DATA_PIN -1)
// never constructs a sensor on a GPIO that does not exist.
// ---------------------------------------------------------------------------
static void registerDht22()
{
    const bool isEnabled = deviceConfig.isSensorEnabled(SensorKey::DHT22);
    if (!isEnabled)
    {
        return;
    }
    if (SensorWiring::isConfiguredButUnwired(DHT_DATA_PIN, isEnabled))
    {
        Serial.println("[WARNING] DHT22 configurado pero esta placa no le asigna pin "
                       "— sin datos de DHT22.");
        return;
    }

    // Both early returns above guarantee DHT_DATA_PIN >= 0 here, so the narrowing is safe.
    static DHT22Sensor dhtSensor(static_cast<uint8_t>(DHT_DATA_PIN));
    registry.add(&dhtSensor);
}

// ---------------------------------------------------------------------------
// Registers the energy meter when it is marked installed, read through the
// board's Modbus link. The NVS flag is never touched here, only visibility:
// a meter marked installed that cannot run says why on serial instead of
// silently reporting no channels.
// ---------------------------------------------------------------------------
static void registerModbusMeter()
{
    const bool isEnabled = deviceConfig.isSensorEnabled(SensorKey::MODBUS_METER);
    if (ModbusAvailability::isConfiguredButExcluded(DL_ENABLE_MODBUS != 0, isEnabled))
    {
        Serial.println("[WARNING] Medidor Modbus configurado pero excluido de este build "
                       "(DL_ENABLE_MODBUS=0) — sin datos de Modbus.");
        return;
    }
    if (!isEnabled)
    {
        return;
    }

    IModbusLink *link = Board::modbusLink();
    if (link == nullptr)
    {
        Serial.println("[WARNING] Medidor Modbus configurado pero esta placa no tiene enlace "
                       "Modbus — sin datos de Modbus.");
        return;
    }
    static ModbusEnergyMeter energyMeter(*link, Meters::EMPRO);
    registry.add(&energyMeter);
}

// ---------------------------------------------------------------------------
// Registers the sensors marked as installed during provisioning.
// ---------------------------------------------------------------------------
static void registerConfiguredSensors()
{
    if (deviceConfig.isSensorEnabled(SensorKey::BMP280))
    {
        registry.add(&bmpSensor);
    }

    registerDht22();

    registerModbusMeter();

    if (registry.sensorCount() == 0)
    {
        Serial.println("[WARNING] Ningun sensor habilitado. Abri el setup para activarlos.");
    }
}

// ---------------------------------------------------------------------------
// Loads credentials from NVS, falling back to the compile-time values so a
// freshly flashed board keeps working without anyone typing anything.
// ---------------------------------------------------------------------------
static void applyStoredCredentials()
{
    char ssid[CREDENTIAL_MAX_LENGTH];
    char wifiPass[CREDENTIAL_MAX_LENGTH];
    char host[CREDENTIAL_MAX_LENGTH];
    char user[CREDENTIAL_MAX_LENGTH];
    char pass[CREDENTIAL_MAX_LENGTH];

    deviceConfig.credential(CredentialKey::WifiSsid, ssid, sizeof(ssid), WIFI_SSID);
    deviceConfig.credential(CredentialKey::WifiPassword, wifiPass, sizeof(wifiPass), WIFI_PASSWORD);
    deviceConfig.credential(CredentialKey::MqttHost, host, sizeof(host), MQTT_HOST);
    deviceConfig.credential(CredentialKey::MqttUser, user, sizeof(user), MQTT_USER);
    deviceConfig.credential(CredentialKey::MqttPassword, pass, sizeof(pass), MQTT_PASSWORD);

    wifiTransport.setCredentials(ssid, wifiPass);
    mqttManager.configure(host, MQTT_PORT, user, pass);

    Serial.printf("[Config] WiFi \"%s\", broker %s:%d\n", ssid, host, MQTT_PORT);
}

static void configureLoRaWAN()
{
    char devEui[CREDENTIAL_MAX_LENGTH];
    char joinEui[CREDENTIAL_MAX_LENGTH];
    char appKey[CREDENTIAL_MAX_LENGTH];
    deviceConfig.credential(CredentialKey::LoraDevEui, devEui, sizeof(devEui), nullptr);
    deviceConfig.credential(CredentialKey::LoraJoinEui, joinEui, sizeof(joinEui), nullptr);
    deviceConfig.credential(CredentialKey::LoraAppKey, appKey, sizeof(appKey), nullptr);
    loraTransport.configure(Board::uplinkRadio(), devEui, joinEui, appKey);
}

static ITransport *selectTransport()
{
    switch (deviceConfig.transport())
    {
    case TransportKind::LORAWAN:
        configureLoRaWAN();
        return &loraTransport;
    case TransportKind::WIFI_MQTT:
    default:
        return &wifiTransport;
    }
}

// ---------------------------------------------------------------------------
// Matches the message format to the configured transport. Runs before any
// task starts, so the pointers never change while they are read.
// ---------------------------------------------------------------------------
static void selectPayloadFormat()
{
    isBinaryPayload = deviceConfig.transport() == TransportKind::LORAWAN;
    codec = isBinaryPayload ? static_cast<IPayloadCodec *>(&compactCodec) : &jsonCodec;
    outbox = isBinaryPayload ? static_cast<ILocalBuffer *>(&hexBuffer) : &localBuffer;
    Serial.printf("[Codec] Formato: %s\n", codec->name());
}

// ---------------------------------------------------------------------------
// setup
// ---------------------------------------------------------------------------
void setup()
{
    Serial.begin(115200);
    delay(500);

    const char *resetReason = DeviceInfo::resetReason();
    emissionLedger.reset(resetReason);

    Serial.println("\n========================================");
    Serial.println(" Datalogger ESP32 — Booting");
    Serial.printf(" Placa: %s\n", Board::name());
    Serial.printf(" Device ID: %s\n", DeviceInfo::deviceId());
    Serial.printf(" Reinicio previo: %s\n", resetReason);
    Serial.println("========================================");

    // 1. Restore configuration and run the setup menu if needed
    deviceConfig.begin();

    // Seed the factory defaults from config.h on the very first boot, so the
    // compile-time value is the starting point rather than dead configuration.
    // From then on NVS is the source of truth and this never runs again.
    if (!deviceConfig.isProvisioned())
    {
        deviceConfig.setSamplingIntervalMs(DEFAULT_SAMPLING_INTERVAL_MS);
        deviceConfig.setTransmitIntervalMs(DEFAULT_SAMPLING_INTERVAL_MS);
    }

    Provisioning::runIfNeeded(deviceConfig);

    samplingInterval.store(deviceConfig.samplingIntervalMs());
    transmitInterval.store(
        deviceConfig.transport() == TransportKind::LORAWAN
            ? ConfigLimits::clampLoRaWANTransmitMs(deviceConfig.transmitIntervalMs())
            : deviceConfig.transmitIntervalMs());
    bootCount = deviceConfig.nextBootCount();
    Serial.printf("[Config] Arranque numero %lu\n", (unsigned long)bootCount);

    // 2. Credentials: NVS is the source of truth, seeded on first boot from
    //    config.h so the existing build-and-go workflow keeps working.
    applyStoredCredentials();

    // 3. Local buffer, before anything can produce a reading to persist
    selectPayloadFormat();
    outbox->begin();

    // 4. Initialize shared buses before any sensor uses them
    Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);

    // The board's own interface (W5500 on the XIAO). It also points the meter
    // link at the stored address, so it runs before the meter registers.
    if (!Board::beginNetwork(deviceConfig))
    {
        Serial.println("[Red] La interfaz de la placa no inicio - el medidor no tendra datos.");
    }

    // 5. Register and initialize the configured sensors
    registerConfiguredSensors();
    registry.beginAll();

    // 6. Bring up the selected transport
    transport = selectTransport();
    Serial.printf("[Transport] Seleccionado: %s\n", transport->name());

    if (!transport->begin())
    {
        Serial.println("[Transport] No inicializo — se reintenta en segundo plano.");
    }

    // 7. Remote configuration updates (MQTT only for now)
    mqttManager.setConfigCallback([](int newInterval)
                                  {
        samplingInterval.store((uint32_t)newInterval);
        deviceConfig.setSamplingIntervalMs((uint32_t)newInterval);
        if (transmitInterval.load() < (uint32_t)newInterval)
        {
            transmitInterval.store((uint32_t)newInterval);
        } });

    // 8. Create inter-task queue
    IHistoryLog *historyLog = Board::historyLog();
    dataQueue = xQueueCreate(DATA_QUEUE_DEPTH, sizeof(SensorReading));
    if (historyLog != nullptr)
    {
        historyQueue = xQueueCreate(HISTORY_QUEUE_DEPTH, sizeof(HistoryRecord));
    }
    if (dataQueue == nullptr || (historyLog != nullptr && historyQueue == nullptr))
    {
        Serial.println("[ERROR] No se pudo crear la cola FreeRTOS. Reiniciando...");
        ESP.restart();
    }

    // 9. Watchdog, armed before the tasks it supervises exist
    if (!Watchdog::begin(WatchdogConfig::TIMEOUT_S))
    {
        Serial.println("[ERROR] No se pudo configurar el watchdog.");
    }

    // 10. Spawn FreeRTOS tasks
    xTaskCreatePinnedToCore(sensorTask, "SensorTask", 8192, nullptr, 1, nullptr, 0);
    xTaskCreatePinnedToCore(networkTask, "NetworkTask", 8192, nullptr, 1, nullptr, 1);
    if (historyLog != nullptr)
    {
        // 6 KB: FatFs/VFS calls plus a few small path buffers; records live in static storage.
        xTaskCreatePinnedToCore(historyTask, "HistoryTask", 6144, historyLog, 1, nullptr, 1);
    }
    else
    {
        Serial.println("[SD] Esta placa no tiene tarjeta SD — historial desactivado.");
    }

    Serial.printf("[Setup] Listo. Muestreo cada %lu ms, envio cada %lu ms.\n",
                  (unsigned long)samplingInterval.load(),
                  (unsigned long)transmitInterval.load());
    if (Provisioning::HAS_MENU_KEY)
    {
        Serial.println("[Setup] Tecla m: abrir la configuracion en cualquier momento.");
    }
    Serial.println("========================================\n");
}

// ---------------------------------------------------------------------------
// loop — intentionally empty.
// FreeRTOS manages all work through the pinned tasks above. Deleting the
// Arduino loopTask frees ~8KB of stack on Core 1.
// ---------------------------------------------------------------------------
void loop()
{
    vTaskDelete(nullptr);
}
