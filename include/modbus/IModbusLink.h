#pragma once

#include <stdint.h>

/** @brief Outcome of one Modbus read, as far as the caller needs to tell them apart. */
enum class ModbusStatus : uint8_t
{
    OK,
    TIMEOUT,       ///< No complete answer within the link's response timeout.
    BAD_FRAME,     ///< An answer arrived but failed validation.
    EXCEPTION,     ///< The meter answered with a Modbus exception.
    NOT_CONNECTED, ///< No connection to the meter, or a reconnect is still backing off.
};

/**
 * @brief How a meter's registers are fetched, independent of the wire.
 *
 * ModbusEnergyMeter talks only to this, so the transport (TCP today, RTU over
 * RS-485 if it comes back) is one class and never touches the register map.
 */
class IModbusLink
{
public:
    virtual ~IModbusLink() = default;

    /** @brief Prepares the link. @return false when it cannot work at all (e.g. no meter address).
     */
    virtual bool begin() = 0;

    /**
     * @brief Reads `count` consecutive registers starting at `start`.
     * @param out  Receives `count` words; left untouched unless the status is OK.
     */
    virtual ModbusStatus readRegisters(uint8_t unitId, uint8_t functionCode, uint16_t start,
                                       uint16_t count, uint16_t *out) = 0;
};

/** @return Short status name for logs, e.g. "timeout". */
inline const char *modbusStatusName(ModbusStatus status)
{
    switch (status)
    {
    case ModbusStatus::OK:
        return "ok";
    case ModbusStatus::TIMEOUT:
        return "timeout";
    case ModbusStatus::BAD_FRAME:
        return "trama invalida";
    case ModbusStatus::EXCEPTION:
        return "excepcion";
    case ModbusStatus::NOT_CONNECTED:
        return "sin conexion";
    }
    return "desconocido"; // no default above, so -Wswitch flags a new status
}
