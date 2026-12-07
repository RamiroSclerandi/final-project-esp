#pragma once

#include "core/ISensor.h"
#include "modbus/IModbusLink.h"
#include "sensors/RegisterMap.h"

/**
 * @brief Any Modbus energy meter, described by a MeterMap and read through an
 *        IModbusLink.
 *
 * Demonstrates that ISensor models "a source of N channels" rather than "one
 * chip": a meter contributes a dozen channels through the same interface a
 * two-channel BMP280 uses. Supporting another meter model means another map;
 * another wire (RTU over RS-485) means another link. Neither touches this class.
 *
 * One read() issues one transaction per map block. Channels of a failed block
 * are invalid, never a 0 reading. Over TCP a timeout or bad frame also drops
 * the connection, so the link's backoff skips the remaining blocks of that
 * round: one failure usually invalidates every channel until the reconnect.
 */
class ModbusEnergyMeter : public ISensor
{
public:
    /** The link and the map must outlive the meter (typically globals). */
    ModbusEnergyMeter(IModbusLink &link, const MeterMap &map);

    /** @return false when the map does not fit the meter's buffers or the link cannot start. */
    bool begin() override;
    bool read() override;
    uint8_t channelCount() const override;
    Measurement channelAt(uint8_t index) const override;
    const char *getName() const override;

private:
    /** @return true when every block fits the protocol limit and the word buffer. */
    bool isMapUsable() const;
    void logBlockChange(uint8_t block, ModbusStatus status);

    IModbusLink &_link;
    const MeterMap &_map;
    bool _isMapUsable;
    uint16_t _words[RegisterMap::MAX_WORDS];
    uint16_t *_blockWords[RegisterMap::MAX_BLOCKS];
    bool _blockOk[RegisterMap::MAX_BLOCKS];
    ModbusStatus _lastStatus[RegisterMap::MAX_BLOCKS];
    bool _hasLoggedStatus[RegisterMap::MAX_BLOCKS]; ///< false until a block's first read
};
