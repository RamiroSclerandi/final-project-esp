#include "transport/LoRaWANTransport.h"

#include "config/LoRaWANKeys.h"

#include <Arduino.h>

void LoRaWANTransport::configure(IUplinkRadio *radio, const char *devEui, const char *joinEui,
                                 const char *appKey)
{
    _radio = radio;
    _hasKeys = LoRaWANKeys::parse(devEui, joinEui, appKey, _keys);
}

bool LoRaWANTransport::begin()
{
    if (_radio == nullptr)
    {
        Serial.println("[LoRaWAN] Esta placa no tiene radio. Elegí WiFi en el setup (tecla 1).");
        return false;
    }
    if (!_hasKeys)
    {
        Serial.println("[LoRaWAN] Faltan claves o no son validas: cargá DevEUI, JoinEUI y AppKey "
                       "en el setup (teclas i, j, k).");
        return false;
    }
    return startRadio();
}

bool LoRaWANTransport::startRadio()
{
    _isStarted = _radio->begin(_keys);
    if (!_isStarted)
    {
        _backoff.recordFailure();
    }
    return _isStarted;
}

bool LoRaWANTransport::isReady() const
{
    return _isStarted && _radio->isJoined();
}

void LoRaWANTransport::poll()
{
    if (_radio == nullptr || !_hasKeys || isReady() || !_backoff.shouldRetry())
    {
        return;
    }
    if (!_isStarted && !startRadio())
    {
        return;
    }
    joinNetwork();
}

void LoRaWANTransport::joinNetwork()
{
    if (!_radio->join())
    {
        _backoff.recordFailure();
        return;
    }
    _backoff.recordSuccess();
    _ackPolicy.reset();
}

bool LoRaWANTransport::send(const uint8_t *payload, size_t length)
{
    if (!isReady() || length > MAX_UPLINK_BYTES)
    {
        return false;
    }

    switch (_radio->send(payload, length, _ackPolicy.shouldConfirm()))
    {
    case UplinkResult::SENT:
        _ackPolicy.recordUnconfirmed();
        return true;
    case UplinkResult::ACKED:
        _ackPolicy.recordAck();
        return true;
    case UplinkResult::MISSED_ACK:
        handleMissedAck();
        // Transmitted: only the acknowledgement is missing, the data may have arrived.
        return true;
    case UplinkResult::NOT_JOINED:
    case UplinkResult::FAILED:
        break;
    }
    return false;
}

void LoRaWANTransport::handleMissedAck()
{
    _ackPolicy.recordMissedAck();
    if (_ackPolicy.isRejoinDue())
    {
        Serial.println("[LoRaWAN] Varias confirmaciones perdidas: se repite el alta en la red.");
        _radio->forgetSession();
        _ackPolicy.reset();
    }
}

size_t LoRaWANTransport::maxPayloadSize() const
{
    return MAX_UPLINK_BYTES;
}

int LoRaWANTransport::linkQuality() const
{
    return _radio != nullptr ? _radio->lastRssi() : 0;
}

uint32_t LoRaWANTransport::millisOffline() const
{
    // poll() already restarts the radio and the join. Rebooting would add
    // nothing and would reset seq and meta.lost every 30 min.
    return 0;
}

const char *LoRaWANTransport::name() const
{
    return "lorawan";
}

bool LoRaWANTransport::canReplayBacklog() const
{
    return false;
}
