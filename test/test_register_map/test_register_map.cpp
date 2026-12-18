// Register maps as data, the pure decoder that turns raw block words into
// Measurements, and the generic meter that reads a map through a link. The
// EMpro map is checked against HALLAZGOS.md section 4 and one read cycle.
#include <unity.h>

#include <math.h>
#include <string.h>

#include "core/MeasurementAccumulator.h"
#include "modbus/ModbusTcpFrame.h"
#include "modbus/IModbusLink.h"
#include "sensors/ModbusEnergyMeter.h"
#include "sensors/RegisterMap.h"
#include "sensors/meters/EmproMap.h"

void setUp() {}
void tearDown() {}

namespace
{
    // Two small blocks: words [10..13] and [20..21].
    const RegisterBlock TEST_BLOCKS[] = {{10, 4}, {20, 2}};
    const RegisterDef TEST_REGISTERS[] = {
        {10, RegisterType::FLOAT32_LOW_WORD_FIRST, 1.0f, Channel::VOLTAGE, Tag::L1, Unit::VOLT},
        {12, RegisterType::FLOAT32_LOW_WORD_FIRST, 0.001f, Channel::POWER, Tag::TOTAL,
         Unit::KILOWATT},
        {20, RegisterType::FLOAT32_LOW_WORD_FIRST, 1.0f, Channel::FREQUENCY, Tag::NONE,
         Unit::HERTZ},
        // Straddles the end of the second block: never readable.
        {21, RegisterType::FLOAT32_LOW_WORD_FIRST, 1.0f, Channel::CURRENT, Tag::L1, Unit::AMPERE},
        // Outside every block.
        {30, RegisterType::FLOAT32_LOW_WORD_FIRST, 1.0f, Channel::CURRENT, Tag::L2, Unit::AMPERE},
    };
    const MeterMap TEST_MAP = {"TEST", 0x03, 255, TEST_BLOCKS, 2, TEST_REGISTERS, 5};

    // 230.5 V = 0x43668000, 12500 W = 0x46435000, 50 Hz = 0x42480000; low word first.
    uint16_t firstBlock[4] = {0x8000, 0x4366, 0x5000, 0x4643};
    uint16_t secondBlock[2] = {0x0000, 0x4248};
    const uint16_t *const BLOCK_WORDS[] = {firstBlock, secondBlock};

    /** Fills `words` with 1.0f floats, low word first, so every aligned register decodes. */
    void fillWithOnes(uint16_t *words, uint16_t count)
    {
        for (uint16_t i = 0; i + 1 < count; i += 2)
        {
            words[i] = 0x0000;
            words[i + 1] = 0x3F80;
        }
    }

    const RegisterDef *findEmpro(const char *channel, const char *tag)
    {
        for (uint8_t i = 0; i < Meters::EMPRO.registerCount; i++)
        {
            const RegisterDef &def = Meters::EMPRO.registers[i];
            if (strcmp(def.channel, channel) == 0 && strcmp(def.tag, tag) == 0)
            {
                return &def;
            }
        }
        return nullptr;
    }
}

void test_decode_applies_the_float_word_order(void)
{
    const bool ok[] = {true, true};
    const Measurement m = RegisterMap::decode(TEST_MAP, 0, BLOCK_WORDS, ok);

    TEST_ASSERT_TRUE(m.valid);
    TEST_ASSERT_EQUAL_FLOAT(230.5f, m.value);
    TEST_ASSERT_EQUAL_STRING(Channel::VOLTAGE, m.channel);
    TEST_ASSERT_EQUAL_STRING(Tag::L1, m.tag);
    TEST_ASSERT_EQUAL(Unit::VOLT, m.unit);
}

void test_decode_applies_the_scale(void)
{
    const bool ok[] = {true, true};
    const Measurement m = RegisterMap::decode(TEST_MAP, 1, BLOCK_WORDS, ok);

    TEST_ASSERT_TRUE(m.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 12.5f, m.value);
    TEST_ASSERT_EQUAL(Unit::KILOWATT, m.unit);
}

void test_decode_reads_from_the_block_that_holds_the_register(void)
{
    const bool ok[] = {true, true};
    const Measurement m = RegisterMap::decode(TEST_MAP, 2, BLOCK_WORDS, ok);

    TEST_ASSERT_TRUE(m.valid);
    TEST_ASSERT_EQUAL_FLOAT(50.0f, m.value);
}

void test_decode_is_invalid_when_its_block_failed(void)
{
    const bool ok[] = {true, false};
    const Measurement m = RegisterMap::decode(TEST_MAP, 2, BLOCK_WORDS, ok);

    // The channel metadata still describes the slot: the accumulator relies on it.
    TEST_ASSERT_FALSE(m.valid);
    TEST_ASSERT_EQUAL_STRING(Channel::FREQUENCY, m.channel);
    TEST_ASSERT_EQUAL(Unit::HERTZ, m.unit);

    // The other block is unaffected.
    TEST_ASSERT_TRUE(RegisterMap::decode(TEST_MAP, 0, BLOCK_WORDS, ok).valid);
}

void test_decode_is_invalid_when_the_register_is_outside_every_block(void)
{
    const bool ok[] = {true, true};
    TEST_ASSERT_FALSE(RegisterMap::decode(TEST_MAP, 3, BLOCK_WORDS, ok).valid);
    TEST_ASSERT_FALSE(RegisterMap::decode(TEST_MAP, 4, BLOCK_WORDS, ok).valid);
}

void test_decode_is_invalid_for_nan_and_infinity(void)
{
    uint16_t nanBlock[4] = {0x0000, 0x7FC0, 0x0000, 0x7F80}; // NaN, +inf
    const uint16_t *const words[] = {nanBlock, secondBlock};
    const bool ok[] = {true, true};

    TEST_ASSERT_FALSE(RegisterMap::decode(TEST_MAP, 0, words, ok).valid);
    TEST_ASSERT_FALSE(RegisterMap::decode(TEST_MAP, 1, words, ok).valid);
}

void test_decode_is_invalid_for_an_index_past_the_map(void)
{
    const bool ok[] = {true, true};
    TEST_ASSERT_FALSE(RegisterMap::decode(TEST_MAP, 5, BLOCK_WORDS, ok).valid);
}

void test_empro_map_identity(void)
{
    TEST_ASSERT_EQUAL_STRING("EMPRO", Meters::EMPRO.name);
    TEST_ASSERT_EQUAL_HEX8(0x03, Meters::EMPRO.functionCode);
    TEST_ASSERT_EQUAL_UINT8(255, Meters::EMPRO.unitId);
    TEST_ASSERT_EQUAL_UINT8(2, Meters::EMPRO.blockCount);
    TEST_ASSERT_EQUAL_UINT16(32768, Meters::EMPRO.blocks[0].start);
    TEST_ASSERT_EQUAL_UINT16(69, Meters::EMPRO.blocks[0].count);
    TEST_ASSERT_EQUAL_UINT16(37638, Meters::EMPRO.blocks[1].start);
    TEST_ASSERT_EQUAL_UINT16(76, Meters::EMPRO.blocks[1].count);
}

void test_empro_map_fits_what_one_meter_read_can_fetch(void)
{
    TEST_ASSERT_EQUAL_UINT8(12, Meters::EMPRO.registerCount);
    TEST_ASSERT_TRUE(Meters::EMPRO.registerCount <= MeasurementAccumulator::MAX_CHANNELS);
    TEST_ASSERT_TRUE(Meters::EMPRO.blockCount <= RegisterMap::MAX_BLOCKS);

    uint16_t totalWords = 0;
    for (uint8_t b = 0; b < Meters::EMPRO.blockCount; b++)
    {
        TEST_ASSERT_TRUE(Meters::EMPRO.blocks[b].count <= ModbusTcp::MAX_READ_REGISTERS);
        totalWords += Meters::EMPRO.blocks[b].count;
    }
    TEST_ASSERT_TRUE(totalWords <= RegisterMap::MAX_WORDS);
}

void test_every_empro_register_decodes_from_its_block(void)
{
    // Every register lies inside a block iff the decoder finds valid words for it.
    // Both EMpro blocks start on an even address, so 1.0f lands on each register.
    static uint16_t instantaneous[69];
    static uint16_t energy[76];
    fillWithOnes(instantaneous, 69);
    fillWithOnes(energy, 76);
    const uint16_t *const words[] = {instantaneous, energy};
    const bool ok[] = {true, true};

    for (uint8_t i = 0; i < Meters::EMPRO.registerCount; i++)
    {
        const Measurement m = RegisterMap::decode(Meters::EMPRO, i, words, ok);
        TEST_ASSERT_TRUE_MESSAGE(m.valid, Meters::EMPRO.registers[i].channel);
        TEST_ASSERT_FLOAT_WITHIN(1e-6f, Meters::EMPRO.registers[i].scale, m.value);
    }
}

void test_decode_is_invalid_when_the_map_declares_too_many_blocks(void)
{
    // A malformed map must not index past the caller's per-block arrays.
    const MeterMap oversized = {"BAD",          0x03, 255, TEST_BLOCKS, RegisterMap::MAX_BLOCKS + 1,
                                TEST_REGISTERS, 5};
    const bool ok[] = {true, true};

    TEST_ASSERT_FALSE(RegisterMap::decode(oversized, 0, BLOCK_WORDS, ok).valid);
}

void test_empro_map_addresses_and_units(void)
{
    const RegisterDef *voltage = findEmpro(Channel::VOLTAGE, Tag::L1);
    const RegisterDef *powerTotal = findEmpro(Channel::POWER, Tag::TOTAL);
    const RegisterDef *voltageL31 = findEmpro(Channel::VOLTAGE, Tag::L31);
    const RegisterDef *energy = findEmpro(Channel::ACTIVE_ENERGY, Tag::TOTAL);
    TEST_ASSERT_NOT_NULL(voltage);
    TEST_ASSERT_NOT_NULL(powerTotal);
    TEST_ASSERT_NOT_NULL(voltageL31);
    TEST_ASSERT_NOT_NULL(energy);

    TEST_ASSERT_EQUAL_UINT16(32774, voltage->address);
    TEST_ASSERT_EQUAL(Unit::VOLT, voltage->unit);
    TEST_ASSERT_EQUAL_UINT16(32790, powerTotal->address);
    TEST_ASSERT_EQUAL(Unit::KILOWATT, powerTotal->unit);
    TEST_ASSERT_EQUAL_FLOAT(0.001f, powerTotal->scale);
    TEST_ASSERT_EQUAL_UINT16(32772, voltageL31->address);
    TEST_ASSERT_EQUAL(Unit::VOLT, voltageL31->unit);
    TEST_ASSERT_EQUAL_UINT16(37638, energy->address);
    TEST_ASSERT_EQUAL(Unit::KILOWATTHOUR, energy->unit);
    TEST_ASSERT_EQUAL_FLOAT(0.001f, energy->scale);
}

void test_empro_publishes_the_agreed_channel_set(void)
{
    struct Expected
    {
        const char *channel;
        const char *tag;
        uint16_t address;
    };
    const Expected expected[] = {
        {Channel::VOLTAGE, Tag::L1, 32774},  {Channel::VOLTAGE, Tag::L2, 32776},
        {Channel::VOLTAGE, Tag::L3, 32778},  {Channel::VOLTAGE, Tag::L12, 32768},
        {Channel::VOLTAGE, Tag::L23, 32770}, {Channel::VOLTAGE, Tag::L31, 32772},
        {Channel::CURRENT, Tag::L1, 32782},  {Channel::CURRENT, Tag::L2, 32784},
        {Channel::CURRENT, Tag::L3, 32786},  {Channel::FREQUENCY, Tag::NONE, 32780},
        {Channel::POWER, Tag::TOTAL, 32790}, {Channel::ACTIVE_ENERGY, Tag::TOTAL, 37638},
    };

    TEST_ASSERT_EQUAL_UINT8(sizeof(expected) / sizeof(expected[0]), Meters::EMPRO.registerCount);
    for (const Expected &item : expected)
    {
        const RegisterDef *def = findEmpro(item.channel, item.tag);
        TEST_ASSERT_NOT_NULL_MESSAGE(def, item.channel);
        TEST_ASSERT_EQUAL_UINT16(item.address, def->address);
    }
}

void test_empro_channel_and_tag_pairs_are_unique(void)
{
    // A duplicate pair would merge two series into one row on the backend.
    for (uint8_t i = 0; i < Meters::EMPRO.registerCount; i++)
    {
        for (uint8_t j = (uint8_t)(i + 1); j < Meters::EMPRO.registerCount; j++)
        {
            const RegisterDef &a = Meters::EMPRO.registers[i];
            const RegisterDef &b = Meters::EMPRO.registers[j];
            TEST_ASSERT_FALSE(strcmp(a.channel, b.channel) == 0 && strcmp(a.tag, b.tag) == 0);
        }
    }
}

namespace
{
    /** Records every request and answers each word pair with 1.0f, unless told to fail. */
    class FakeModbusLink : public IModbusLink
    {
    public:
        struct Call
        {
            uint8_t unitId;
            uint8_t functionCode;
            uint16_t start;
            uint16_t count;
        };

        bool begin() override { return true; }

        ModbusStatus readRegisters(uint8_t unitId, uint8_t functionCode, uint16_t start,
                                   uint16_t count, uint16_t *out) override
        {
            if (callCount < 8)
            {
                calls[callCount] = {unitId, functionCode, start, count};
            }
            callCount++;
            if (start == failingStart)
            {
                return ModbusStatus::TIMEOUT;
            }
            for (uint16_t i = 0; i < count; i++)
            {
                out[i] = (i % 2 == 0) ? 0x0000 : 0x3F80;
            }
            return ModbusStatus::OK;
        }

        Call calls[8] = {};
        uint8_t callCount = 0;
        uint16_t failingStart = 0xFFFF;
    };
}

void test_meter_reads_each_block_in_one_transaction(void)
{
    FakeModbusLink link;
    ModbusEnergyMeter meter(link, TEST_MAP);
    TEST_ASSERT_TRUE(meter.begin());

    TEST_ASSERT_TRUE(meter.read());

    TEST_ASSERT_EQUAL_UINT8(2, link.callCount);
    TEST_ASSERT_EQUAL_UINT8(255, link.calls[0].unitId);
    TEST_ASSERT_EQUAL_HEX8(0x03, link.calls[0].functionCode);
    TEST_ASSERT_EQUAL_UINT16(10, link.calls[0].start);
    TEST_ASSERT_EQUAL_UINT16(4, link.calls[0].count);
    TEST_ASSERT_EQUAL_UINT16(20, link.calls[1].start);
    TEST_ASSERT_EQUAL_UINT16(2, link.calls[1].count);
}

void test_meter_publishes_the_map_through_isensor(void)
{
    FakeModbusLink link;
    ModbusEnergyMeter meter(link, TEST_MAP);
    meter.begin();
    meter.read();

    TEST_ASSERT_EQUAL_STRING("TEST", meter.getName());
    TEST_ASSERT_EQUAL_UINT8(5, meter.channelCount());
    const Measurement power = meter.channelAt(1);
    TEST_ASSERT_TRUE(power.valid);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.001f, power.value); // 1.0 W scaled to kW
}

void test_meter_failed_block_invalidates_only_its_channels(void)
{
    FakeModbusLink link;
    link.failingStart = 20;
    ModbusEnergyMeter meter(link, TEST_MAP);
    meter.begin();

    TEST_ASSERT_TRUE(meter.read()); // the first block still answered
    TEST_ASSERT_TRUE(meter.channelAt(0).valid);
    TEST_ASSERT_FALSE(meter.channelAt(2).valid);
    TEST_ASSERT_EQUAL_STRING(Channel::FREQUENCY, meter.channelAt(2).channel);
}

void test_meter_reports_nothing_valid_when_every_block_fails(void)
{
    FakeModbusLink link;
    const RegisterBlock oneBlock[] = {{10, 4}};
    const MeterMap map = {"ONE", 0x03, 255, oneBlock, 1, TEST_REGISTERS, 2};
    link.failingStart = 10;
    ModbusEnergyMeter meter(link, map);
    meter.begin();

    TEST_ASSERT_FALSE(meter.read());
    TEST_ASSERT_FALSE(meter.channelAt(0).valid);
    TEST_ASSERT_FALSE(meter.channelAt(1).valid);
}

void test_meter_channels_are_invalid_before_the_first_read(void)
{
    FakeModbusLink link;
    ModbusEnergyMeter meter(link, TEST_MAP);
    meter.begin();

    const Measurement m = meter.channelAt(0);
    TEST_ASSERT_FALSE(m.valid);
    TEST_ASSERT_EQUAL_STRING(Channel::VOLTAGE, m.channel); // the accumulator needs the layout
}

void test_meter_rejects_a_block_over_the_protocol_limit(void)
{
    FakeModbusLink link;
    const RegisterBlock tooWide[] = {{10, 126}};
    const MeterMap map = {"WIDE", 0x03, 255, tooWide, 1, TEST_REGISTERS, 1};
    ModbusEnergyMeter meter(link, map);

    TEST_ASSERT_FALSE(meter.begin());
    TEST_ASSERT_FALSE(meter.read());
    TEST_ASSERT_EQUAL_UINT8(0, link.callCount);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_decode_applies_the_float_word_order);
    RUN_TEST(test_decode_applies_the_scale);
    RUN_TEST(test_decode_reads_from_the_block_that_holds_the_register);
    RUN_TEST(test_decode_is_invalid_when_its_block_failed);
    RUN_TEST(test_decode_is_invalid_when_the_register_is_outside_every_block);
    RUN_TEST(test_decode_is_invalid_for_nan_and_infinity);
    RUN_TEST(test_decode_is_invalid_for_an_index_past_the_map);
    RUN_TEST(test_empro_map_identity);
    RUN_TEST(test_empro_map_fits_what_one_meter_read_can_fetch);
    RUN_TEST(test_every_empro_register_decodes_from_its_block);
    RUN_TEST(test_decode_is_invalid_when_the_map_declares_too_many_blocks);
    RUN_TEST(test_empro_map_addresses_and_units);
    RUN_TEST(test_empro_publishes_the_agreed_channel_set);
    RUN_TEST(test_empro_channel_and_tag_pairs_are_unique);
    RUN_TEST(test_meter_reads_each_block_in_one_transaction);
    RUN_TEST(test_meter_publishes_the_map_through_isensor);
    RUN_TEST(test_meter_failed_block_invalidates_only_its_channels);
    RUN_TEST(test_meter_reports_nothing_valid_when_every_block_fails);
    RUN_TEST(test_meter_channels_are_invalid_before_the_first_read);
    RUN_TEST(test_meter_rejects_a_block_over_the_protocol_limit);
    return UNITY_END();
}
