#include "sensors/RegisterMap.h"

#include "modbus/ModbusTcpFrame.h"

#include <math.h>

namespace
{
    constexpr int8_t NO_BLOCK = -1;

    /** @return Index of the block holding every word of `def`, or NO_BLOCK. */
    int8_t findBlock(const MeterMap &map, const RegisterDef &def)
    {
        const uint32_t first = def.address;
        const uint32_t end = first + RegisterMap::wordCount(def.type);
        for (uint8_t b = 0; b < map.blockCount; b++)
        {
            const RegisterBlock &block = map.blocks[b];
            if (first >= block.start && end <= (uint32_t)block.start + block.count)
            {
                return (int8_t)b;
            }
        }
        return NO_BLOCK;
    }

    float decodeRaw(RegisterType type, const uint16_t *words)
    {
        switch (type)
        {
        case RegisterType::FLOAT32_LOW_WORD_FIRST:
        default:
            return ModbusTcp::decodeFloat32LowWordFirst(words[0], words[1]);
        }
    }
}

uint8_t RegisterMap::wordCount(RegisterType type)
{
    switch (type)
    {
    case RegisterType::FLOAT32_LOW_WORD_FIRST:
    default:
        return 2;
    }
}

Measurement RegisterMap::decode(const MeterMap &map, uint8_t index,
                                const uint16_t *const blockWords[], const bool blockOk[])
{
    if (index >= map.registerCount)
    {
        return {"", Tag::NONE, Unit::NONE, 0.0f, false};
    }

    const RegisterDef &def = map.registers[index];
    Measurement result = {def.channel, def.tag, def.unit, 0.0f, false};

    const int8_t block = findBlock(map, def);
    if (block == NO_BLOCK || !blockOk[block])
    {
        return result;
    }

    const uint16_t offset = (uint16_t)(def.address - map.blocks[block].start);
    const float value = decodeRaw(def.type, &blockWords[block][offset]) * def.scale;

    // A meter reports NaN for a value it cannot measure; publishing it would
    // break JSON and look like a reading.
    if (!isfinite(value))
    {
        return result;
    }

    result.value = value;
    result.valid = true;
    return result;
}
