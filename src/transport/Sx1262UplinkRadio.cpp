#include "transport/Sx1262UplinkRadio.h"

#include "BoardPins.h"

#include <Arduino.h>
#include <SPI.h>

namespace
{
    // Its own namespace on purpose: a factory reset must not erase the
    // DevNonce, because the network server rejects one it has already seen.
    constexpr char NVS_NAMESPACE[] = "lorawan";
    constexpr char KEY_NONCES[] = "nonces";
    constexpr char KEY_SESSION[] = "session";
}

Sx1262UplinkRadio::Sx1262UplinkRadio()
    : _chip(new Module(LORA_NSS_PIN, LORA_DIO1_PIN, LORA_RST_PIN, LORA_BUSY_PIN, SPI)),
      _node(&_chip, &AU915, SUB_BAND)
{
}

bool Sx1262UplinkRadio::begin(const OtaaKeys &keys)
{
    pinMode(LORA_ANT_SW_PIN, OUTPUT);
    digitalWrite(LORA_ANT_SW_PIN, HIGH);
    SPI.begin(LORA_SCK_PIN, LORA_MISO_PIN, LORA_MOSI_PIN);

    int16_t state = _chip.begin();
    if (state == RADIOLIB_ERR_NONE)
    {
        state = _chip.setDio2AsRfSwitch(true);
    }
    if (state == RADIOLIB_ERR_NONE)
    {
        // A null nwkKey selects LoRaWAN 1.0.x; any other pointer means 1.1.
        state = _node.beginOTAA(keys.joinEui, keys.devEui, nullptr, keys.appKey);
    }
    if (state != RADIOLIB_ERR_NONE)
    {
        Serial.printf("[LoRaWAN] La radio no inicio (codigo %d).\n", state);
        return false;
    }

    _store.begin(NVS_NAMESPACE, false);
    restoreSavedState();
    Serial.println("[LoRaWAN] Radio SX1262 iniciada.");
    return true;
}

void Sx1262UplinkRadio::restoreSavedState()
{
    // After beginOTAA(), which clears both. RadioLib checks each buffer against
    // the keys and rejects it if they changed, which leads to a new join.
    uint8_t nonces[RADIOLIB_LORAWAN_NONCES_BUF_SIZE];
    if (_store.getBytes(KEY_NONCES, nonces, sizeof(nonces)) != sizeof(nonces) ||
        _node.setBufferNonces(nonces) != RADIOLIB_ERR_NONE)
    {
        return;
    }
    uint8_t session[RADIOLIB_LORAWAN_SESSION_BUF_SIZE];
    if (_store.getBytes(KEY_SESSION, session, sizeof(session)) == sizeof(session))
    {
        _node.setBufferSession(session);
    }
}

void Sx1262UplinkRadio::saveNonces()
{
    _store.putBytes(KEY_NONCES, _node.getBufferNonces(), RADIOLIB_LORAWAN_NONCES_BUF_SIZE);
}

void Sx1262UplinkRadio::saveSession()
{
    _store.putBytes(KEY_SESSION, _node.getBufferSession(), RADIOLIB_LORAWAN_SESSION_BUF_SIZE);
}

bool Sx1262UplinkRadio::join()
{
    Serial.println("[LoRaWAN] Uniendo a la red (OTAA)...");
    const int16_t state = _node.activateOTAA();
    // Every join request uses up a DevNonce, answered or not.
    saveNonces();

    const bool isRestored = state == RADIOLIB_LORAWAN_SESSION_RESTORED;
    if (!isRestored && state != RADIOLIB_LORAWAN_NEW_SESSION)
    {
        Serial.printf("[LoRaWAN] Sin alta (codigo %d%s).\n", state,
                      state == RADIOLIB_ERR_NO_JOIN_ACCEPT ? ": nadie respondio" : "");
        return false;
    }
    if (!fixDataRate())
    {
        return false;
    }
    _isJoined = true;
    saveSession();
    if (isRestored)
    {
        Serial.println("[LoRaWAN] Sesion anterior recuperada, sin alta nueva.");
        return true;
    }
    Serial.println("[LoRaWAN] Alta aceptada por la red.");
    logDownlink();
    return true;
}

bool Sx1262UplinkRadio::fixDataRate()
{
    // Without ADR the server cannot move the node to a rate that breaks the dwell limit.
    _node.setADR(false);
    const int16_t state = _node.setDatarate(DATA_RATE);
    if (state != RADIOLIB_ERR_NONE)
    {
        Serial.printf("[LoRaWAN] Velocidad DR%u rechazada (codigo %d).\n", (unsigned)DATA_RATE,
                      state);
        forgetSession();
        return false;
    }
    return true;
}

bool Sx1262UplinkRadio::isJoined() const
{
    return _isJoined;
}

void Sx1262UplinkRadio::forgetSession()
{
    _node.clearSession();
    _store.remove(KEY_SESSION);
    _isJoined = false;
}

UplinkResult Sx1262UplinkRadio::send(const uint8_t *payload, size_t length, bool isConfirmed)
{
    LoRaWANEvent_t downlink = {};
    const int16_t state = _node.sendReceive(payload, length, PORT, isConfirmed, nullptr, &downlink);

    if (state == RADIOLIB_ERR_NETWORK_NOT_JOINED)
    {
        forgetSession();
        return UplinkResult::NOT_JOINED;
    }
    // Even a failed uplink advances the frame counter, and the server drops repeated ones.
    saveSession();
    if (state < RADIOLIB_ERR_NONE)
    {
        Serial.printf("[LoRaWAN] Error de envio (codigo %d).\n", state);
        return UplinkResult::FAILED;
    }
    if (state > 0)
    {
        logDownlink();
    }
    if (!isConfirmed)
    {
        return UplinkResult::SENT;
    }
    Serial.println(downlink.confirming ? "[LoRaWAN] Confirmado por la red."
                                       : "[LoRaWAN] Sin confirmacion de la red.");
    return downlink.confirming ? UplinkResult::ACKED : UplinkResult::MISSED_ACK;
}

void Sx1262UplinkRadio::logDownlink()
{
    _lastRssi = (int)_chip.getRSSI();
    Serial.printf("[LoRaWAN] Señal recibida: RSSI %d dBm, SNR %.1f dB\n", _lastRssi,
                  _chip.getSNR());
}

int Sx1262UplinkRadio::lastRssi() const
{
    return _lastRssi;
}
