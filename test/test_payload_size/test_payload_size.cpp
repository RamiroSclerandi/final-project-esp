// Worst-case datalogger.v1 message on the XIAO: every EMpro channel plus the
// BMP280, all valid, long float values and every meta field at its widest. It
// must fit the WiFi/MQTT payload limit, or each reading would be dropped as
// oversize. Both the raw (one sample) and the aggregated window are checked.
#include <unity.h>

#include <stdio.h>

#include "codec/JsonCodec.h"
#include "sensors/SensorRegistry.h"
#include "sensors/meters/EmproMap.h"
#include "transport/MqttLimits.h"

#include "../support/FakeSensor.h"

void setUp() {}
void tearDown() {}

namespace
{
    constexpr uint32_t WIDEST_U32 = 4294967295UL;
    constexpr uint8_t EXPECTED_CHANNELS = 14; // 12 EMpro + 2 BMP280

    Measurement empro[MeasurementAccumulator::MAX_CHANNELS];
    Measurement bmp[2];

    /** Long, signed values: every significant digit a float32 prints. */
    float longValue(uint8_t index, uint16_t round)
    {
        return -1234.56789f - (float)index * 0.0123457f - (float)round * 0.000731f;
    }

    void fillValues(FakeSensor &meter, FakeSensor &barometer, uint16_t round)
    {
        for (uint8_t i = 0; i < Meters::EMPRO.registerCount; i++)
        {
            meter.setValue(i, longValue(i, round), true);
        }
        barometer.setValue(0, -12.3456789f - (float)round * 0.000731f, true);
        barometer.setValue(1, 1013.25671f + (float)round * 0.000731f, true);
    }

    PayloadMeta widestMeta()
    {
        PayloadMeta meta{};
        meta.rssi = -100;
        meta.sequence = WIDEST_U32;
        meta.bootCount = WIDEST_U32;
        meta.lostCount = WIDEST_U32;
        meta.resetReason = "brownout";
        meta.storeKind = "littlefs";
        meta.storeUsedPct = 100;
        meta.storePending = WIDEST_U32;
        meta.storeDropped = WIDEST_U32;
        return meta;
    }

    /** Encodes `rounds` sampling rounds as one message and checks it fits. */
    void assertWorstCaseFits(uint16_t rounds)
    {
        for (uint8_t i = 0; i < Meters::EMPRO.registerCount; i++)
        {
            const RegisterDef &def = Meters::EMPRO.registers[i];
            empro[i] = {def.channel, def.tag, def.unit, 0.0f, true};
        }
        bmp[0] = {Channel::TEMPERATURE, Tag::NONE, Unit::CELSIUS, 0.0f, true};
        bmp[1] = {Channel::PRESSURE, Tag::NONE, Unit::HECTOPASCAL, 0.0f, true};
        FakeSensor meter(Meters::EMPRO.name, empro, Meters::EMPRO.registerCount);
        FakeSensor barometer("BMP280", bmp, 2);

        SensorRegistry registry;
        registry.add(&barometer);
        registry.add(&meter);
        MeasurementAccumulator accumulator;
        accumulator.reset(registry);
        for (uint16_t round = 0; round < rounds; round++)
        {
            fillValues(meter, barometer, round);
            accumulator.accumulate(registry);
        }

        static uint8_t out[8192];
        JsonCodec codec;
        const size_t written = codec.encode(accumulator, widestMeta(), out, sizeof(out));

        char message[96];
        snprintf(message, sizeof(message), "encoded %u B for %u channels, %u rounds",
                 (unsigned)written, (unsigned)accumulator.channelCount(), (unsigned)rounds);
        TEST_MESSAGE(message);

        TEST_ASSERT_EQUAL_UINT8(EXPECTED_CHANNELS, accumulator.channelCount());
        TEST_ASSERT_TRUE(written > 0);
        TEST_ASSERT_TRUE_MESSAGE(written <= MqttLimits::MAX_PAYLOAD_BYTES, message);
    }
}

void test_worst_case_raw_message_fits_the_mqtt_limit(void)
{
    assertWorstCaseFits(1);
}

void test_worst_case_aggregated_message_fits_the_mqtt_limit(void)
{
    // n > 1 adds min, max and n to every channel; 10000 rounds makes n 5 digits wide.
    assertWorstCaseFits(10000);
}

void test_mqtt_buffer_holds_the_payload_plus_topic_and_header(void)
{
    TEST_ASSERT_TRUE(MqttLimits::CLIENT_BUFFER_BYTES >= MqttLimits::MAX_PAYLOAD_BYTES + 64);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_worst_case_raw_message_fits_the_mqtt_limit);
    RUN_TEST(test_worst_case_aggregated_message_fits_the_mqtt_limit);
    RUN_TEST(test_mqtt_buffer_holds_the_payload_plus_topic_and_header);
    return UNITY_END();
}
