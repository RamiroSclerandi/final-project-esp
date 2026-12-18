#include "sensors/meters/EmproMap.h"

// Addresses from the official register table (HALLAZGOS.md section 4). Every
// value is a float32 sent low word first. Power and energy arrive in W and Wh;
// scale 0.001 publishes them in the kW/kWh units the backend already knows.
namespace
{
    constexpr RegisterType F32 = RegisterType::FLOAT32_LOW_WORD_FIRST;
    constexpr float TO_KILO = 0.001f; // W -> kW, Wh -> kWh

    // Two reads per cycle, both under the 125-register protocol limit:
    // instantaneous values 32768-32836, non-resettable energy 37638-37713.
    // Wider than the registers decoded below on purpose: these are the two
    // queries validated in HALLAZGOS.md section 4, and the energy block also
    // holds exported and reactive energy, planned as follow-up channels.
    const RegisterBlock BLOCKS[] = {
        {32768, 69},
        {37638, 76},
    };

    // The channel set agreed for the first deployment: phase and line voltages,
    // currents, frequency, total active power and imported active energy.
    const RegisterDef REGISTERS[] = {
        {32774, F32, 1.0f, Channel::VOLTAGE, Tag::L1, Unit::VOLT},
        {32776, F32, 1.0f, Channel::VOLTAGE, Tag::L2, Unit::VOLT},
        {32778, F32, 1.0f, Channel::VOLTAGE, Tag::L3, Unit::VOLT},
        {32768, F32, 1.0f, Channel::VOLTAGE, Tag::L12, Unit::VOLT},
        {32770, F32, 1.0f, Channel::VOLTAGE, Tag::L23, Unit::VOLT},
        {32772, F32, 1.0f, Channel::VOLTAGE, Tag::L31, Unit::VOLT},
        {32782, F32, 1.0f, Channel::CURRENT, Tag::L1, Unit::AMPERE},
        {32784, F32, 1.0f, Channel::CURRENT, Tag::L2, Unit::AMPERE},
        {32786, F32, 1.0f, Channel::CURRENT, Tag::L3, Unit::AMPERE},
        {32780, F32, 1.0f, Channel::FREQUENCY, Tag::NONE, Unit::HERTZ},
        {32790, F32, TO_KILO, Channel::POWER, Tag::TOTAL, Unit::KILOWATT},
        {37638, F32, TO_KILO, Channel::ACTIVE_ENERGY, Tag::TOTAL, Unit::KILOWATTHOUR},
    };
}

const MeterMap Meters::EMPRO = {
    "EMPRO",
    0x03, // FC03; the EMpro answers FC04 the same way
    // The EMpro ignores the unit id for addressing but echoes it back, and the
    // parser requires that echo. 255 (the Modbus TCP convention) is the id the
    // meter was validated with in HALLAZGOS.md section 4.
    255,
    BLOCKS,                                   // blocks
    sizeof(BLOCKS) / sizeof(BLOCKS[0]),       // blockCount
    REGISTERS,                                // registers
    sizeof(REGISTERS) / sizeof(REGISTERS[0]), // registerCount
};
