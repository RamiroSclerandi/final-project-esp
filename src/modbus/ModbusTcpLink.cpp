#include "modbus/ModbusTcpLink.h"

#include "core/Deadline.h"
#include "core/WatchdogConfig.h"
#include "sensors/RegisterMap.h"

#include <Arduino.h>

// sensorTask feeds the task watchdog once per sampling round, and a meter
// read is one transaction per block. Even if every block paid a full connect
// plus a full response timeout, the round must stay far below the watchdog.
// In practice it is bounded tighter: a failure drops the connection and the
// backoff skips the reconnect for the remaining blocks of that round.
static_assert(RegisterMap::MAX_BLOCKS *
                      (ModbusTcpLink::CONNECT_TIMEOUT_MS + ModbusTcpLink::RESPONSE_TIMEOUT_MS) <
                  WatchdogConfig::TIMEOUT_S * 1000UL / 2,
              "A worst-case meter read must stay under half the task watchdog timeout");

ModbusTcpLink::ModbusTcpLink(Client &client, ReadinessCheck isNetworkReady)
    : _client(client), _isNetworkReady(isNetworkReady), _server(), _port(ModbusTcp::DEFAULT_PORT),
      _transactionId(0), _frame{}
{
}

void ModbusTcpLink::setServer(const IPAddress &address, uint16_t port)
{
    _server = address;
    _port = port;
}

bool ModbusTcpLink::begin()
{
    if ((uint32_t)_server == 0)
    {
        Serial.println("[Modbus] Sin IP del medidor: configurala en el setup.");
        return false;
    }
    Serial.printf("[Modbus] Medidor en %s:%u (Modbus TCP).\n", _server.toString().c_str(),
                  (unsigned)_port);
    return true;
}

ModbusStatus ModbusTcpLink::readRegisters(uint8_t unitId, uint8_t functionCode, uint16_t start,
                                          uint16_t count, uint16_t *out)
{
    if (!ensureConnected())
    {
        return ModbusStatus::NOT_CONNECTED;
    }

    uint8_t request[ModbusTcp::READ_REQUEST_SIZE];
    const uint16_t id = ++_transactionId;
    if (ModbusTcp::buildReadRequest(id, unitId, functionCode, start, count, request,
                                    sizeof(request)) == 0)
    {
        return ModbusStatus::BAD_FRAME;
    }
    if (_client.write(request, sizeof(request)) != sizeof(request))
    {
        dropConnection();
        return ModbusStatus::NOT_CONNECTED;
    }

    size_t frameSize = 0;
    const ModbusStatus received = receiveFrame(&frameSize);
    if (received != ModbusStatus::OK)
    {
        dropConnection();
        return received;
    }

    const ModbusTcp::ReadResult result =
        ModbusTcp::parseReadResponse(_frame, frameSize, id, unitId, functionCode, out, count);
    if (result.status == ModbusTcp::ParseStatus::EXCEPTION)
    {
        // A well-formed refusal: the stream is still in sync, keep the connection.
        return ModbusStatus::EXCEPTION;
    }
    if (result.status != ModbusTcp::ParseStatus::OK)
    {
        dropConnection();
        return ModbusStatus::BAD_FRAME;
    }
    return ModbusStatus::OK;
}

bool ModbusTcpLink::ensureConnected()
{
    // Interface down (no W5500, no address yet, cable out): never dial. A dial
    // would wait out the connect timeout on sensorTask, or leave over WiFi.
    if (_isNetworkReady != nullptr && !_isNetworkReady())
    {
        if (_client.connected())
        {
            _client.stop(); // a socket on a dead interface only times out later
        }
        return false;
    }
    if (_client.connected())
    {
        return true;
    }
    // No meter address configured: begin() already said so, never dial 0.0.0.0.
    if ((uint32_t)_server == 0)
    {
        return false;
    }
    if (!_backoff.shouldRetry())
    {
        return false;
    }

    if (_client.connect(_server, _port))
    {
        _backoff.recordSuccess();
        Serial.printf("[Modbus] Conectado a %s:%u.\n", _server.toString().c_str(), (unsigned)_port);
        return true;
    }

    _client.stop();
    _backoff.recordFailure();
    Serial.printf("[Modbus] No se pudo conectar a %s:%u (intento %lu).\n",
                  _server.toString().c_str(), (unsigned)_port,
                  (unsigned long)_backoff.consecutiveFailures());
    return false;
}

void ModbusTcpLink::dropConnection()
{
    // A late answer to a timed-out request would otherwise be read as the
    // answer to the next one; a fresh connection cannot carry it.
    _client.stop();
    _backoff.recordFailure();
}

bool ModbusTcpLink::readExact(uint8_t *buffer, size_t length, uint32_t startMs)
{
    size_t received = 0;
    while (received < length)
    {
        if (Deadline::hasElapsed(millis(), startMs, RESPONSE_TIMEOUT_MS))
        {
            return false;
        }
        if (_client.available() <= 0)
        {
            if (!_client.connected())
            {
                return false;
            }
            delay(5); // yields, so the idle task and sensorTask's core keep running
            continue;
        }
        const int got = _client.read(buffer + received, length - received);
        if (got > 0)
        {
            received += (size_t)got;
        }
    }
    return true;
}

ModbusStatus ModbusTcpLink::receiveFrame(size_t *frameSize)
{
    // One deadline for the whole answer, header and body together.
    const uint32_t startMs = millis();
    if (!readExact(_frame, ModbusTcp::MBAP_HEADER_SIZE, startMs))
    {
        return ModbusStatus::TIMEOUT;
    }

    const size_t remaining = ModbusTcp::remainingBytesAfterHeader(_frame);
    if (remaining == 0 || ModbusTcp::MBAP_HEADER_SIZE + remaining > sizeof(_frame))
    {
        return ModbusStatus::BAD_FRAME;
    }
    if (!readExact(_frame + ModbusTcp::MBAP_HEADER_SIZE, remaining, startMs))
    {
        return ModbusStatus::TIMEOUT;
    }

    *frameSize = ModbusTcp::MBAP_HEADER_SIZE + remaining;
    return ModbusStatus::OK;
}
