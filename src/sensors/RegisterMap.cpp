#include "sensors/RegisterMap.h"

#include "modbus/ModbusTcpFrame.h"

#include <math.h>

namespace
{
    /**
     * @return Index of the block holding every word of `def`, or
     *         map.blockCount when none does (or the type has no known width).
     */
    uint8_t findBlock(const MeterMap &map, const RegisterDef &def)
    {
        const uint8_t width = RegisterMap::wordCount(def.type);
        const uint32_t first = def.address;
        const uint32_t end = first + width;
        for (uint8_t b = 0; b < map.blockCount; b++)
        {
            const RegisterBlock &block = map.blocks[b];
            if (width > 0 && first >= block.start && end <= (uint32_t)block.start + block.count)
            {
                return b;
            }
        }
        return map.blockCount;
    }

    float decodeRaw(RegisterType type, const uint16_t *words)
    {
        // No default: -Wswitch then flags a new type that is not decoded here.
        switch (type)
        {
        case RegisterType::FLOAT32_LOW_WORD_FIRST:
            return ModbusTcp::decodeFloat32LowWordFirst(words[0], words[1]);
        }
        return NAN; // an unknown type never becomes a valid reading
    }
}

uint8_t RegisterMap::wordCount(RegisterType type)
{
    switch (type)
    {
    case RegisterType::FLOAT32_LOW_WORD_FIRST:
        return 2;
    }
    return 0;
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

    // The caller's per-block arrays hold at most MAX_BLOCKS entries.
    if (map.blockCount > MAX_BLOCKS)
    {
        return result;
    }

    const uint8_t block = findBlock(map, def);
    if (block >= map.blockCount || !blockOk[block])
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
