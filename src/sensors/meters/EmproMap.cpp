#include "sensors/meters/EmproMap.h"

// Addresses from the official register table (HALLAZGOS.md section 4). Every
// value is a float32 sent low word first. Powers and energy arrive in W, var,
// VA and Wh; scale 0.001 publishes them in the kW/kvar/kVA/kWh units the
// backend already knows.
namespace
{
    constexpr RegisterType F32 = RegisterType::FLOAT32_LOW_WORD_FIRST;
    constexpr float KILO = 0.001f;

    // Two reads per cycle, both under the 125-register protocol limit:
    // instantaneous values 32768-32836, non-resettable energy 37638-37713.
    // Wider than the registers decoded below on purpose: these are the two
    // queries validated in HALLAZGOS.md section 4, and the energy block also
    // holds exported and reactive energy, planned as follow-up channels.
    const RegisterBlock BLOCKS[] = {
        {32768, 69},
        {37638, 76},
    };

    const RegisterDef REGISTERS[] = {
        {32774, F32, 1.0f, Channel::VOLTAGE, Tag::L1, Unit::VOLT},
        {32776, F32, 1.0f, Channel::VOLTAGE, Tag::L2, Unit::VOLT},
        {32778, F32, 1.0f, Channel::VOLTAGE, Tag::L3, Unit::VOLT},
        {32780, F32, 1.0f, Channel::FREQUENCY, Tag::NONE, Unit::HERTZ},
        {32782, F32, 1.0f, Channel::CURRENT, Tag::L1, Unit::AMPERE},
        {32784, F32, 1.0f, Channel::CURRENT, Tag::L2, Unit::AMPERE},
        {32786, F32, 1.0f, Channel::CURRENT, Tag::L3, Unit::AMPERE},
        {32798, F32, KILO, Channel::POWER, Tag::L1, Unit::KILOWATT},
        {32800, F32, KILO, Channel::POWER, Tag::L2, Unit::KILOWATT},
        {32802, F32, KILO, Channel::POWER, Tag::L3, Unit::KILOWATT},
        {32790, F32, KILO, Channel::POWER, Tag::TOTAL, Unit::KILOWATT},
        {32804, F32, KILO, Channel::REACTIVE_POWER, Tag::L1, Unit::KILOVAR},
        {32806, F32, KILO, Channel::REACTIVE_POWER, Tag::L2, Unit::KILOVAR},
        {32808, F32, KILO, Channel::REACTIVE_POWER, Tag::L3, Unit::KILOVAR},
        {32792, F32, KILO, Channel::REACTIVE_POWER, Tag::TOTAL, Unit::KILOVAR},
        {32810, F32, KILO, Channel::APPARENT_POWER, Tag::L1, Unit::KILOVOLTAMPERE},
        {32812, F32, KILO, Channel::APPARENT_POWER, Tag::L2, Unit::KILOVOLTAMPERE},
        {32814, F32, KILO, Channel::APPARENT_POWER, Tag::L3, Unit::KILOVOLTAMPERE},
        {32794, F32, KILO, Channel::APPARENT_POWER, Tag::TOTAL, Unit::KILOVOLTAMPERE},
        {32816, F32, 1.0f, Channel::POWER_FACTOR, Tag::L1, Unit::NONE},
        {32818, F32, 1.0f, Channel::POWER_FACTOR, Tag::L2, Unit::NONE},
        {32820, F32, 1.0f, Channel::POWER_FACTOR, Tag::L3, Unit::NONE},
        {32796, F32, 1.0f, Channel::POWER_FACTOR, Tag::TOTAL, Unit::NONE},
        {37638, F32, KILO, Channel::ACTIVE_ENERGY, Tag::TOTAL, Unit::KILOWATTHOUR},
    };
}

const MeterMap Meters::EMPRO = {
    "EMPRO",
    0x03,   // FC03; the EMpro answers FC04 the same way
    255,    // ignored by the EMpro over TCP; 255 is the Modbus TCP convention
    BLOCKS, // blocks
    sizeof(BLOCKS) / sizeof(BLOCKS[0]),       // blockCount
    REGISTERS,                                // registers
    sizeof(REGISTERS) / sizeof(REGISTERS[0]), // registerCount
};
