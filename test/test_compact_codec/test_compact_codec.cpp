// Byte-level contract of the LoRaWAN uplink. The golden in
// test/fixtures/lorawan.v1/ is shared with the ingest worker's decoder: it was
// built independently of this codec, so both ends are checked against it.
#include <unity.h>

#include <cmath>
#include <cstdio>
#include <string>

#include "codec/CompactBinaryCodec.h"
#include "sensors/SensorRegistry.h"
#include "sensors/meters/EmproMap.h"
#include "transport/LoRaWANTransport.h"

#include "../support/FakeSensor.h"

void setUp() {}
void tearDown() {}

namespace
{
    constexpr size_t MASK_OFFSET = 10;
    constexpr size_t VOLTAGE_L1_OFFSET = 12;
    constexpr size_t POWER_OFFSET = 35;
    constexpr size_t ENERGY_OFFSET = 38;
    constexpr uint16_t ALL_METER_BITS = 0x0FFF;
    constexpr uint8_t METER_CHANNELS = 12;
    constexpr uint8_t VOLTAGE_L1_INDEX = 0;
    constexpr uint8_t CURRENT_L1_INDEX = 6;
    constexpr uint8_t POWER_INDEX = 10;
    constexpr uint8_t ENERGY_INDEX = 11;

    // In EmproMap order: U L-N, U L-L, I, f, P, Ea+.
    constexpr float METER_VALUES[METER_CHANNELS] = {231.5f, 230.3f, 229.8f, 400.3f,
                                                    401.5f, 399.8f, 18.5f,  18.0f,
                                                    17.25f, 50.02f, 12.5f,  12345.68f};

    /** The XIAO's meter, plus a barometer whose channels the uplink must leave out. */
    struct Node
    {
        Measurement meterChannels[METER_CHANNELS];
        Measurement barometerChannels[2];
        FakeSensor meter{Meters::EMPRO.name, meterChannels, METER_CHANNELS};
        FakeSensor barometer{"BMP280", barometerChannels, 2};
        SensorRegistry registry;
        MeasurementAccumulator accumulator;
        PayloadMeta meta{};
        uint8_t out[64] = {};

        Node()
        {
            TEST_ASSERT_EQUAL_UINT8(METER_CHANNELS, Meters::EMPRO.registerCount);
            for (uint8_t i = 0; i < METER_CHANNELS; i++)
            {
                const RegisterDef &def = Meters::EMPRO.registers[i];
                meterChannels[i] = {def.channel, def.tag, def.unit, METER_VALUES[i], true};
            }
            barometerChannels[0] = {Channel::TEMPERATURE, Tag::NONE, Unit::CELSIUS, 28.58f, true};
            barometerChannels[1] = {Channel::PRESSURE, Tag::NONE, Unit::HECTOPASCAL, 998.2f, true};
            registry.add(&barometer);
            registry.add(&meter);
            accumulator.reset(registry);
            meta.bootCount = 12;
            meta.sequence = 345;
            meta.lostCount = 3;
        }

        size_t encode(size_t capacity = sizeof(out))
        {
            return CompactBinaryCodec().encode(accumulator, meta, out, capacity);
        }

        uint16_t mask() const { return (uint16_t)(out[MASK_OFFSET] << 8 | out[MASK_OFFSET + 1]); }
    };

    std::string toHex(const uint8_t *bytes, size_t length)
    {
        std::string text;
        char pair[3];
        for (size_t i = 0; i < length; i++)
        {
            std::snprintf(pair, sizeof(pair), "%02X", bytes[i]);
            text += pair;
        }
        return text;
    }

    std::string readGolden(const char *name)
    {
        const std::string path =
            std::string(NATIVE_PROJECT_DIR) + "/test/fixtures/lorawan.v1/" + name;
        FILE *file = std::fopen(path.c_str(), "rb");
        TEST_ASSERT_NOT_NULL_MESSAGE(file, path.c_str());
        char line[160] = {};
        const size_t length = std::fread(line, 1, sizeof(line) - 1, file);
        std::fclose(file);
        std::string text(line, length);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
        {
            text.pop_back();
        }
        return text;
    }
}

void test_all_valid_channels_match_the_golden()
{
    Node node;
    node.accumulator.accumulate(node.registry);
    const size_t written = node.encode();
    TEST_ASSERT_EQUAL_STRING(readGolden("all_valid.hex").c_str(), toHex(node.out, written).c_str());
}

void test_message_leaves_room_for_mac_commands()
{
    TEST_ASSERT_EQUAL_size_t(42, CompactBinaryCodec::MESSAGE_BYTES);
    TEST_ASSERT_LESS_THAN_size_t(LoRaWANTransport::MAX_UPLINK_BYTES,
                                 CompactBinaryCodec::MESSAGE_BYTES);
}

void test_failed_channel_clears_only_its_mask_bit()
{
    Node node;
    node.meter.setValue(VOLTAGE_L1_INDEX, 99.0f, false);
    node.accumulator.accumulate(node.registry);
    TEST_ASSERT_EQUAL_size_t(CompactBinaryCodec::MESSAGE_BYTES, node.encode());
    TEST_ASSERT_EQUAL_HEX16(ALL_METER_BITS & ~0x0001, node.mask());
    TEST_ASSERT_EQUAL_HEX8(0, node.out[VOLTAGE_L1_OFFSET]);
    TEST_ASSERT_EQUAL_HEX8(0, node.out[VOLTAGE_L1_OFFSET + 1]);
}

void test_empty_window_marks_every_channel_invalid()
{
    Node node;
    TEST_ASSERT_EQUAL_size_t(CompactBinaryCodec::MESSAGE_BYTES, node.encode());
    TEST_ASSERT_EQUAL_HEX16(0, node.mask());
}

void test_value_that_does_not_fit_is_invalid_not_clamped()
{
    Node node;
    node.meter.setValue(VOLTAGE_L1_INDEX, 7000.0f, true); // uint16 tenths end at 6553.5
    node.meter.setValue(CURRENT_L1_INDEX, NAN, true);
    node.accumulator.accumulate(node.registry);
    node.encode();
    TEST_ASSERT_EQUAL_HEX16(ALL_METER_BITS & ~0x0041, node.mask());
}

void test_negative_values_use_twos_complement()
{
    Node node;
    node.meter.setValue(POWER_INDEX, -1.5f, true);
    node.accumulator.accumulate(node.registry);
    node.encode();
    TEST_ASSERT_EQUAL_STRING("FFFA24", toHex(node.out + POWER_OFFSET, 3).c_str());
}

void test_window_sends_mean_power_but_latest_energy()
{
    Node node;
    node.meter.setValue(POWER_INDEX, 10.0f, true);
    node.meter.setValue(ENERGY_INDEX, 100.0f, true);
    node.accumulator.accumulate(node.registry);
    node.meter.setValue(POWER_INDEX, 20.0f, true);
    node.meter.setValue(ENERGY_INDEX, 110.0f, true);
    node.accumulator.accumulate(node.registry);
    node.encode();
    TEST_ASSERT_EQUAL_STRING("003A98", toHex(node.out + POWER_OFFSET, 3).c_str());    // 15000 W
    TEST_ASSERT_EQUAL_STRING("00002AF8", toHex(node.out + ENERGY_OFFSET, 4).c_str()); // 110 kWh
}

void test_barometer_channels_are_not_sent()
{
    Node node;
    node.barometer.setValue(0, 99.0f, false);
    node.accumulator.accumulate(node.registry);
    TEST_ASSERT_EQUAL_size_t(CompactBinaryCodec::MESSAGE_BYTES, node.encode());
    TEST_ASSERT_EQUAL_HEX16(ALL_METER_BITS, node.mask());
}

void test_counters_wrap_and_lost_saturates()
{
    Node node;
    node.meta.bootCount = 0x10002;
    node.meta.sequence = 0x10003;
    node.meta.lostCount = 1000;
    node.encode();
    TEST_ASSERT_EQUAL_STRING("00020003", toHex(node.out + 1, 4).c_str());
    TEST_ASSERT_EQUAL_HEX8(0xFF, node.out[9]);
}

void test_short_buffer_writes_nothing()
{
    Node node;
    node.accumulator.accumulate(node.registry);
    TEST_ASSERT_EQUAL_size_t(0, node.encode(CompactBinaryCodec::MESSAGE_BYTES - 1));
    TEST_ASSERT_EQUAL_HEX8(0, node.out[0]);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_all_valid_channels_match_the_golden);
    RUN_TEST(test_message_leaves_room_for_mac_commands);
    RUN_TEST(test_failed_channel_clears_only_its_mask_bit);
    RUN_TEST(test_empty_window_marks_every_channel_invalid);
    RUN_TEST(test_value_that_does_not_fit_is_invalid_not_clamped);
    RUN_TEST(test_negative_values_use_twos_complement);
    RUN_TEST(test_window_sends_mean_power_but_latest_energy);
    RUN_TEST(test_barometer_channels_are_not_sent);
    RUN_TEST(test_counters_wrap_and_lost_saturates);
    RUN_TEST(test_short_buffer_writes_nothing);
    return UNITY_END();
}
