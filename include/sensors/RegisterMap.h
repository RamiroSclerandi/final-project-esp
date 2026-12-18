#pragma once

#include "core/Measurement.h"

#include <stdint.h>

/** @brief How the words of one register are turned into a number. Only what a map uses today. */
enum class RegisterType : uint8_t
{
    FLOAT32_LOW_WORD_FIRST,
};

/** @brief A contiguous run of registers fetched in one Modbus transaction. */
struct RegisterBlock
{
    uint16_t start;
    uint16_t count;
};

/** @brief One published channel: where it lives on the meter and what it means. */
struct RegisterDef
{
    uint16_t address;
    RegisterType type;
    float scale; ///< Multiplied into the raw value, e.g. 0.001 for W -> kW.
    const char *channel;
    const char *tag;
    Unit unit;
};

/**
 * @brief A meter model described as data: which blocks to read and which
 *        channels to publish from them. Supporting another meter means adding
 *        one of these, not another sensor class.
 */
struct MeterMap
{
    const char *name;
    uint8_t functionCode;
    uint8_t unitId;
    const RegisterBlock *blocks;
    uint8_t blockCount;
    const RegisterDef *registers;
    uint8_t registerCount;
};

namespace RegisterMap
{
    /** Most blocks a meter map may declare. */
    constexpr uint8_t MAX_BLOCKS = 4;

    /** Most words a meter keeps across all its blocks (two full 125-register reads). */
    constexpr uint16_t MAX_WORDS = 250;

    /** @return Number of 16-bit registers a value of this type spans; 0 for an unknown type. */
    uint8_t wordCount(RegisterType type);

    /**
     * @brief Decodes register `index` of `map` from the words of the last read.
     * @param blockWords  One pointer per map block to that block's words.
     * @param blockOk     One flag per map block: false when its read failed.
     * @return The channel, invalid when its block failed, when it lies outside
     *         every block, when the map declares more than MAX_BLOCKS blocks,
     *         or when the value is NaN or infinite. A failed
     *         read never becomes a valid 0.
     */
    Measurement decode(const MeterMap &map, uint8_t index, const uint16_t *const blockWords[],
                       const bool blockOk[]);
}
