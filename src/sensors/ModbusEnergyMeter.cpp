#include "sensors/ModbusEnergyMeter.h"

#include "modbus/ModbusTcpFrame.h"

#include <Arduino.h>

ModbusEnergyMeter::ModbusEnergyMeter(IModbusLink &link, const MeterMap &map)
    : _link(link), _map(map), _isMapUsable(false), _words{}, _blockWords{}, _blockOk{},
      _lastStatus{}, _hasLoggedStatus{}
{
}

bool ModbusEnergyMeter::isMapUsable() const
{
    if (_map.blockCount == 0 || _map.blockCount > RegisterMap::MAX_BLOCKS)
    {
        return false;
    }
    uint32_t totalWords = 0;
    for (uint8_t b = 0; b < _map.blockCount; b++)
    {
        const uint16_t count = _map.blocks[b].count;
        if (count == 0 || count > ModbusTcp::MAX_READ_REGISTERS)
        {
            return false;
        }
        totalWords += count;
    }
    return totalWords <= RegisterMap::MAX_WORDS;
}

bool ModbusEnergyMeter::begin()
{
    _isMapUsable = isMapUsable();
    if (!_isMapUsable)
    {
        Serial.printf("[Modbus] El mapa %s no entra en los buffers del medidor.\n", _map.name);
        return false;
    }

    // Blocks sit back to back in _words; isMapUsable() proved they fit.
    uint16_t offset = 0;
    for (uint8_t b = 0; b < _map.blockCount; b++)
    {
        _blockWords[b] = &_words[offset];
        offset = (uint16_t)(offset + _map.blocks[b].count);
    }

    // No probe read here: the meter may sit behind a link that is still coming
    // up (DHCP). read() reports a failed block as invalid channels instead.
    return _link.begin();
}

bool ModbusEnergyMeter::read()
{
    if (!_isMapUsable)
    {
        return false;
    }

    bool isAnyOk = false;
    for (uint8_t b = 0; b < _map.blockCount; b++)
    {
        const RegisterBlock &block = _map.blocks[b];
        const ModbusStatus status = _link.readRegisters(_map.unitId, _map.functionCode, block.start,
                                                        block.count, _blockWords[b]);
        _blockOk[b] = status == ModbusStatus::OK;
        isAnyOk = isAnyOk || _blockOk[b];
        logBlockChange(b, status);
    }
    return isAnyOk;
}

void ModbusEnergyMeter::logBlockChange(uint8_t block, ModbusStatus status)
{
    // The first read of each block is always logged, so a meter that answers at
    // boot says so; after that only changes, so one that stays down does not
    // flood the console on every sampling round.
    if (_hasLoggedStatus[block] && status == _lastStatus[block])
    {
        return;
    }
    _hasLoggedStatus[block] = true;
    _lastStatus[block] = status;
    if (status == ModbusStatus::OK)
    {
        Serial.printf("[Modbus] %s bloque %u: lectura OK.\n", _map.name, (unsigned)block);
        return;
    }
    Serial.printf("[Modbus] %s bloque %u: %s - canales invalidos.\n", _map.name, (unsigned)block,
                  modbusStatusName(status));
}

uint8_t ModbusEnergyMeter::channelCount() const
{
    return _map.registerCount;
}

Measurement ModbusEnergyMeter::channelAt(uint8_t index) const
{
    return RegisterMap::decode(_map, index, _blockWords, _blockOk);
}

const char *ModbusEnergyMeter::getName() const
{
    return _map.name;
}
