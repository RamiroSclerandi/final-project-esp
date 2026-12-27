// LoRaWAN policy: key parsing, which uplinks ask for an acknowledgement, and
// when the transport joins again. The radio itself is a fake.
#include <Arduino.h>
#include <unity.h>

#include "config/LoRaWANKeys.h"
#include "core/ConfigLimits.h"
#include "transport/LoRaWANTransport.h"
#include "transport/UplinkAckPolicy.h"

namespace
{
    // Made-up values: real keys never enter the repository.
    constexpr const char *DEV_EUI = "0011223344556677";
    constexpr const char *JOIN_EUI = "0000000000000000";
    constexpr const char *APP_KEY = "000102030405060708090A0B0C0D0E0F";
    constexpr uint8_t PAYLOAD[] = {1, 0, 2};

    class FakeRadio : public IUplinkRadio
    {
    public:
        bool begin(const OtaaKeys &) override
        {
            beginCalls++;
            return canBegin;
        }
        bool join() override
        {
            joinCalls++;
            joined = canJoin;
            return joined;
        }
        bool isJoined() const override { return joined; }
        void forgetSession() override
        {
            forgetCalls++;
            joined = false;
        }
        UplinkResult send(const uint8_t *, size_t, bool isConfirmed) override
        {
            sendCalls++;
            lastConfirmed = isConfirmed;
            if (hasNextResult)
            {
                return nextResult;
            }
            return isConfirmed ? UplinkResult::ACKED : UplinkResult::SENT;
        }
        int lastRssi() const override { return -97; }

        void answer(UplinkResult result)
        {
            hasNextResult = true;
            nextResult = result;
        }

        bool canBegin = true;
        bool canJoin = true;
        bool joined = false;
        bool lastConfirmed = false;
        bool hasNextResult = false;
        UplinkResult nextResult = UplinkResult::SENT;
        int beginCalls = 0;
        int joinCalls = 0;
        int forgetCalls = 0;
        int sendCalls = 0;
    };

    void bringUp(LoRaWANTransport &transport, FakeRadio &radio)
    {
        transport.configure(&radio, DEV_EUI, JOIN_EUI, APP_KEY);
        transport.begin();
        transport.poll();
    }
}

void setUp() {}
void tearDown() {}

void test_keys_are_read_most_significant_byte_first(void)
{
    OtaaKeys keys = {};
    TEST_ASSERT_TRUE(LoRaWANKeys::parse("0011223344556677", "8899aabbCCDDEEFF", APP_KEY, keys));
    TEST_ASSERT_TRUE(keys.devEui == 0x0011223344556677ULL);
    TEST_ASSERT_TRUE(keys.joinEui == 0x8899AABBCCDDEEFFULL);
    TEST_ASSERT_EQUAL_UINT8(0x00, keys.appKey[0]);
    TEST_ASSERT_EQUAL_UINT8(0x0F, keys.appKey[15]);
}

void test_keys_of_the_wrong_length_or_alphabet_are_rejected(void)
{
    TEST_ASSERT_FALSE(LoRaWANKeys::isHex("", 8));
    TEST_ASSERT_FALSE(LoRaWANKeys::isHex(nullptr, 8));
    TEST_ASSERT_FALSE(LoRaWANKeys::isHex("001122334455667", 8));
    TEST_ASSERT_FALSE(LoRaWANKeys::isHex("00112233445566778", 8));
    TEST_ASSERT_FALSE(LoRaWANKeys::isHex("00:1122334455667", 8));
    TEST_ASSERT_FALSE(LoRaWANKeys::isHex("001122334455667G", 8));
}

void test_first_uplink_and_then_one_in_twelve_asks_for_an_ack(void)
{
    UplinkAckPolicy policy;
    for (int round = 0; round < 2; round++)
    {
        TEST_ASSERT_TRUE(policy.shouldConfirm());
        policy.recordAck();
        for (int i = 0; i < UplinkAckPolicy::CONFIRM_EVERY - 1; i++)
        {
            TEST_ASSERT_FALSE(policy.shouldConfirm());
            policy.recordUnconfirmed();
        }
    }
}

void test_missed_ack_makes_the_next_uplinks_ask_until_one_arrives(void)
{
    UplinkAckPolicy policy;
    policy.recordMissedAck();
    TEST_ASSERT_TRUE(policy.shouldConfirm());
    TEST_ASSERT_FALSE(policy.isRejoinDue());
    policy.recordAck();
    TEST_ASSERT_FALSE(policy.shouldConfirm());
}

void test_transport_without_a_radio_never_becomes_ready(void)
{
    LoRaWANTransport transport;
    transport.configure(nullptr, DEV_EUI, JOIN_EUI, APP_KEY);
    TEST_ASSERT_FALSE(transport.begin());
    transport.poll();
    TEST_ASSERT_FALSE(transport.isReady());
    TEST_ASSERT_FALSE(transport.send(PAYLOAD, sizeof(PAYLOAD)));
}

void test_transport_with_bad_keys_never_touches_the_radio(void)
{
    FakeRadio radio;
    LoRaWANTransport transport;
    transport.configure(&radio, DEV_EUI, JOIN_EUI, "");
    TEST_ASSERT_FALSE(transport.begin());
    transport.poll();
    TEST_ASSERT_EQUAL_INT(0, radio.beginCalls);
    TEST_ASSERT_EQUAL_INT(0, radio.joinCalls);
}

void test_transport_joins_from_poll_and_then_sends(void)
{
    FakeRadio radio;
    LoRaWANTransport transport;
    transport.configure(&radio, DEV_EUI, JOIN_EUI, APP_KEY);
    TEST_ASSERT_TRUE(transport.begin());
    TEST_ASSERT_EQUAL_INT(0, radio.joinCalls);
    TEST_ASSERT_FALSE(transport.isReady());

    transport.poll();
    TEST_ASSERT_TRUE(transport.isReady());
    TEST_ASSERT_TRUE(transport.send(PAYLOAD, sizeof(PAYLOAD)));
    TEST_ASSERT_TRUE(radio.lastConfirmed);
    TEST_ASSERT_EQUAL_INT(-97, transport.linkQuality());
}

void test_failed_join_waits_before_the_next_attempt(void)
{
    FakeRadio radio;
    radio.canJoin = false;
    LoRaWANTransport transport;
    bringUp(transport, radio);
    transport.poll();
    TEST_ASSERT_EQUAL_INT(1, radio.joinCalls);
    TEST_ASSERT_FALSE(transport.send(PAYLOAD, sizeof(PAYLOAD)));
    TEST_ASSERT_EQUAL_INT(0, radio.sendCalls);
}

void test_radio_that_did_not_start_is_retried_before_joining(void)
{
    FakeRadio radio;
    radio.canBegin = false;
    LoRaWANTransport transport;
    bringUp(transport, radio);
    TEST_ASSERT_EQUAL_INT(1, radio.beginCalls);
    TEST_ASSERT_EQUAL_INT(0, radio.joinCalls);
}

void test_repeated_missed_acks_drop_the_session(void)
{
    FakeRadio radio;
    LoRaWANTransport transport;
    bringUp(transport, radio);
    radio.answer(UplinkResult::MISSED_ACK);
    for (int i = 0; i < UplinkAckPolicy::MAX_MISSED_ACKS; i++)
    {
        TEST_ASSERT_EQUAL_INT(0, radio.forgetCalls);
        // It was transmitted and may have arrived, so it is not a failed send.
        TEST_ASSERT_TRUE(transport.send(PAYLOAD, sizeof(PAYLOAD)));
    }
    TEST_ASSERT_EQUAL_INT(1, radio.forgetCalls);
    TEST_ASSERT_FALSE(transport.isReady());
    transport.poll();
    TEST_ASSERT_TRUE(transport.isReady());
}

void test_radio_error_is_a_failed_send(void)
{
    FakeRadio radio;
    LoRaWANTransport transport;
    bringUp(transport, radio);
    radio.answer(UplinkResult::FAILED);
    TEST_ASSERT_FALSE(transport.send(PAYLOAD, sizeof(PAYLOAD)));
}

void test_oversize_payload_never_reaches_the_radio(void)
{
    FakeRadio radio;
    LoRaWANTransport transport;
    bringUp(transport, radio);
    uint8_t big[LoRaWANTransport::MAX_UPLINK_BYTES + 1] = {0};
    TEST_ASSERT_FALSE(transport.send(big, sizeof(big)));
    TEST_ASSERT_EQUAL_INT(0, radio.sendCalls);
}

void test_lorawan_does_not_replay_stored_readings(void)
{
    LoRaWANTransport transport;
    TEST_ASSERT_FALSE(transport.canReplayBacklog());
}

void test_lorawan_transmit_interval_has_a_floor(void)
{
    TEST_ASSERT_EQUAL_UINT32(60000, ConfigLimits::clampLoRaWANTransmitMs(5000));
    TEST_ASSERT_EQUAL_UINT32(60000, ConfigLimits::clampLoRaWANTransmitMs(60000));
    TEST_ASSERT_EQUAL_UINT32(300000, ConfigLimits::clampLoRaWANTransmitMs(300000));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_keys_are_read_most_significant_byte_first);
    RUN_TEST(test_keys_of_the_wrong_length_or_alphabet_are_rejected);
    RUN_TEST(test_first_uplink_and_then_one_in_twelve_asks_for_an_ack);
    RUN_TEST(test_missed_ack_makes_the_next_uplinks_ask_until_one_arrives);
    RUN_TEST(test_transport_without_a_radio_never_becomes_ready);
    RUN_TEST(test_transport_with_bad_keys_never_touches_the_radio);
    RUN_TEST(test_transport_joins_from_poll_and_then_sends);
    RUN_TEST(test_failed_join_waits_before_the_next_attempt);
    RUN_TEST(test_radio_that_did_not_start_is_retried_before_joining);
    RUN_TEST(test_repeated_missed_acks_drop_the_session);
    RUN_TEST(test_radio_error_is_a_failed_send);
    RUN_TEST(test_oversize_payload_never_reaches_the_radio);
    RUN_TEST(test_lorawan_does_not_replay_stored_readings);
    RUN_TEST(test_lorawan_transmit_interval_has_a_floor);
    return UNITY_END();
}
