#pragma once

#include "modbus/IModbusLink.h"
#include "modbus/ModbusTcpFrame.h"
#include "transport/ConnectionBackoff.h"

#include <Client.h>
#include <IPAddress.h>

/**
 * @brief Modbus TCP over any Arduino Client (a NetworkClient bound to the
 *        W5500 on the XIAO).
 *
 * Keeps one connection open across reads, as the EMpro expects, and drops it
 * on any timeout or malformed answer so the next read starts from a clean
 * stream. Reconnects are spaced by ConnectionBackoff: a meter that is down
 * then costs nothing per sample instead of a full connect timeout.
 */
class ModbusTcpLink : public IModbusLink
{
public:
    /**
     * Connect timeout the owner must set on the Client (Client::connect() has
     * no timeout parameter). Together with RESPONSE_TIMEOUT_MS it bounds one
     * meter read well under the task watchdog, see ModbusTcpLink.cpp.
     */
    static constexpr uint32_t CONNECT_TIMEOUT_MS = 2000;
    static constexpr uint32_t RESPONSE_TIMEOUT_MS = 1500;
    static constexpr uint16_t DEFAULT_PORT = 502;

    explicit ModbusTcpLink(Client &client);

    /** @brief Sets the meter address. Call before begin(). */
    void setServer(const IPAddress &address, uint16_t port);

    /** @return false when no meter address was configured. Never touches the network. */
    bool begin() override;

    ModbusStatus readRegisters(uint8_t unitId, uint8_t functionCode, uint16_t start, uint16_t count,
                               uint16_t *out) override;

private:
    bool ensureConnected();
    void dropConnection();
    bool readExact(uint8_t *buffer, size_t length, uint32_t startMs);
    ModbusStatus receiveFrame(size_t *frameSize);

    Client &_client;
    IPAddress _server;
    uint16_t _port;
    uint16_t _transactionId;
    ConnectionBackoff _backoff;
    uint8_t _frame[ModbusTcp::MAX_READ_RESPONSE_SIZE];
};
