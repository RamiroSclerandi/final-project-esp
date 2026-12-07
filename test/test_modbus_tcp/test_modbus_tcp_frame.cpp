// Pure Modbus TCP framing: request bytes, response validation and the
// EMpro float32 word order. No socket involved; ModbusTcpLink feeds these
// functions the bytes it read.
#include <unity.h>

#include <math.h>
#include <string.h>

#include "modbus/ModbusTcpFrame.h"

void setUp() {}
void tearDown() {}

namespace
{
    constexpr uint16_t TRANSACTION_ID = 0x1234;
    constexpr uint8_t FC_READ_HOLDING = 0x03;
    constexpr uint8_t UNIT_ID = 0xFF;

    /** Builds a well-formed FC03 response carrying `words`, as the meter would send it. */
    size_t buildResponse(uint8_t *out, uint16_t transactionId, const uint16_t *words,
                         uint8_t wordCount)
    {
        const uint8_t byteCount = (uint8_t)(wordCount * 2);
        const uint16_t length = (uint16_t)(3 + byteCount); // unit id + fc + byte count + data
        out[0] = (uint8_t)(transactionId >> 8);
        out[1] = (uint8_t)(transactionId & 0xFF);
        out[2] = 0;
        out[3] = 0;
        out[4] = (uint8_t)(length >> 8);
        out[5] = (uint8_t)(length & 0xFF);
        out[6] = 0xFF;
        out[7] = FC_READ_HOLDING;
        out[8] = byteCount;
        for (uint8_t i = 0; i < wordCount; i++)
        {
            out[9 + i * 2] = (uint8_t)(words[i] >> 8);
            out[10 + i * 2] = (uint8_t)(words[i] & 0xFF);
        }
        return 9 + (size_t)byteCount;
    }
}

void test_build_read_request_matches_the_wire_bytes(void)
{
    uint8_t request[ModbusTcp::READ_REQUEST_SIZE];
    const size_t written = ModbusTcp::buildReadRequest(TRANSACTION_ID, 255, FC_READ_HOLDING, 32768,
                                                       69, request, sizeof(request));

    const uint8_t expected[] = {0x12, 0x34, 0x00, 0x00, 0x00, 0x06,
                                0xFF, 0x03, 0x80, 0x00, 0x00, 0x45};
    TEST_ASSERT_EQUAL_size_t(sizeof(expected), written);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, request, sizeof(expected));
}

void test_build_read_request_rejects_a_small_buffer(void)
{
    uint8_t request[ModbusTcp::READ_REQUEST_SIZE - 1];
    TEST_ASSERT_EQUAL_size_t(
        0, ModbusTcp::buildReadRequest(1, 255, FC_READ_HOLDING, 0, 2, request, sizeof(request)));
}

void test_build_read_request_rejects_counts_outside_the_protocol_limit(void)
{
    uint8_t request[ModbusTcp::READ_REQUEST_SIZE];
    TEST_ASSERT_EQUAL_size_t(
        0, ModbusTcp::buildReadRequest(1, 255, FC_READ_HOLDING, 0, 0, request, sizeof(request)));
    TEST_ASSERT_EQUAL_size_t(
        0, ModbusTcp::buildReadRequest(1, 255, FC_READ_HOLDING, 0, 126, request, sizeof(request)));
}

void test_remaining_bytes_after_header_excludes_the_unit_id(void)
{
    const uint8_t header[] = {0x00, 0x01, 0x00, 0x00, 0x00, 0x07, 0xFF};
    TEST_ASSERT_EQUAL_size_t(6, ModbusTcp::remainingBytesAfterHeader(header));

    const uint8_t empty[] = {0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0xFF};
    TEST_ASSERT_EQUAL_size_t(0, ModbusTcp::remainingBytesAfterHeader(empty));
}

void test_remaining_bytes_after_header_accepts_the_largest_read_response(void)
{
    // 125 registers: unit id + fc + byte count + 250 data bytes = length 253.
    const uint8_t header[] = {0x00, 0x01, 0x00, 0x00, 0x00, 253, 0xFF};
    TEST_ASSERT_EQUAL_size_t(ModbusTcp::MAX_READ_RESPONSE_SIZE - ModbusTcp::MBAP_HEADER_SIZE,
                             ModbusTcp::remainingBytesAfterHeader(header));
}

void test_remaining_bytes_after_header_rejects_a_length_past_the_largest_response(void)
{
    // The length field is peer-controlled: one byte over the protocol maximum
    // must not become a read the caller's buffer cannot hold.
    const uint8_t header[] = {0x00, 0x01, 0x00, 0x00, 0x00, 254, 0xFF};
    TEST_ASSERT_EQUAL_size_t(0, ModbusTcp::remainingBytesAfterHeader(header));
}

void test_remaining_bytes_after_header_rejects_the_widest_length_field(void)
{
    const uint8_t header[] = {0x00, 0x01, 0x00, 0x00, 0xFF, 0xFF, 0xFF};
    TEST_ASSERT_EQUAL_size_t(0, ModbusTcp::remainingBytesAfterHeader(header));
}

void test_parse_rejects_a_null_registers_buffer(void)
{
    const uint16_t words[] = {1, 2};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID, words, 2);

    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, size, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, nullptr, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::INVALID_ARGUMENT, result.status);
}

void test_parse_valid_response_fills_the_registers(void)
{
    const uint16_t words[] = {0xE979, 0x42F6};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID, words, 2);

    uint16_t registers[2] = {0, 0};
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, size, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::OK, result.status);
    TEST_ASSERT_EQUAL_UINT16(2, result.registerCount);
    TEST_ASSERT_EQUAL_HEX16(0xE979, registers[0]);
    TEST_ASSERT_EQUAL_HEX16(0x42F6, registers[1]);
}

void test_parse_rejects_a_different_transaction_id(void)
{
    const uint16_t words[] = {1, 2};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID + 1, words, 2);

    uint16_t registers[2];
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, size, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::WRONG_TRANSACTION, result.status);
}

void test_parse_rejects_a_nonzero_protocol_id(void)
{
    const uint16_t words[] = {1, 2};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID, words, 2);
    frame[3] = 1;

    uint16_t registers[2];
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, size, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::WRONG_PROTOCOL, result.status);
}

void test_parse_rejects_a_different_function(void)
{
    const uint16_t words[] = {1, 2};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID, words, 2);
    frame[7] = 0x04;

    uint16_t registers[2];
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, size, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::WRONG_FUNCTION, result.status);
}

void test_parse_reports_an_exception_response_and_its_code(void)
{
    // Illegal data address, as the EMpro answers a read outside its map.
    const uint8_t frame[] = {0x12, 0x34, 0x00, 0x00, 0x00, 0x03, 0xFF, 0x83, 0x02};

    uint16_t registers[2];
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, sizeof(frame), TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::EXCEPTION, result.status);
    TEST_ASSERT_EQUAL_HEX8(0x02, result.exceptionCode);
    TEST_ASSERT_EQUAL_UINT16(0, result.registerCount);
}

void test_parse_rejects_a_frame_shorter_than_a_pdu(void)
{
    const uint8_t frame[] = {0x12, 0x34, 0x00, 0x00, 0x00, 0x02, 0xFF, 0x03};

    uint16_t registers[2];
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, sizeof(frame), TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::INCOMPLETE, result.status);
}

void test_parse_rejects_a_truncated_data_section(void)
{
    const uint16_t words[] = {1, 2};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID, words, 2);

    uint16_t registers[2];
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, size - 1, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::WRONG_LENGTH, result.status);
}

void test_parse_rejects_a_byte_count_that_disagrees_with_the_frame(void)
{
    const uint16_t words[] = {1, 2};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID, words, 2);
    frame[8] = 2; // claims one register while four data bytes follow

    uint16_t registers[2];
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, size, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::WRONG_LENGTH, result.status);
}

void test_parse_rejects_an_odd_byte_count(void)
{
    const uint8_t frame[] = {0x12, 0x34, 0x00, 0x00, 0x00, 0x06,
                             0xFF, 0x03, 0x03, 0x01, 0x02, 0x03};

    uint16_t registers[2];
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, sizeof(frame), TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::WRONG_LENGTH, result.status);
}

void test_parse_rejects_an_mbap_length_that_disagrees_with_the_frame(void)
{
    const uint16_t words[] = {1, 2};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID, words, 2);
    frame[5] = (uint8_t)(frame[5] + 2);

    uint16_t registers[2];
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, size, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::WRONG_LENGTH, result.status);
}

void test_parse_rejects_more_registers_than_the_buffer_holds(void)
{
    const uint16_t words[] = {1, 2, 3, 4};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID, words, 4);

    uint16_t registers[3] = {0, 0, 0};
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, size, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 3);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::TOO_MANY_REGISTERS, result.status);
    TEST_ASSERT_EQUAL_UINT16(0, registers[0]);
}

void test_parse_rejects_fewer_registers_than_requested(void)
{
    // A well-formed answer to a different (shorter) request must not pass as
    // ours: the missing words would keep stale values from the last read.
    const uint16_t words[] = {1, 2};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID, words, 2);

    uint16_t registers[4] = {0, 0, 0, 0};
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        frame, size, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 4);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::TOO_FEW_REGISTERS, result.status);
}

void test_parse_rejects_a_different_unit_id(void)
{
    const uint16_t words[] = {1, 2};
    uint8_t frame[32];
    const size_t size = buildResponse(frame, TRANSACTION_ID, words, 2);

    uint16_t registers[2];
    const ModbusTcp::ReadResult result =
        ModbusTcp::parseReadResponse(frame, size, TRANSACTION_ID, 1, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::WRONG_UNIT, result.status);
}

void test_parse_rejects_a_null_frame(void)
{
    uint16_t registers[2];
    const ModbusTcp::ReadResult result = ModbusTcp::parseReadResponse(
        nullptr, 20, TRANSACTION_ID, UNIT_ID, FC_READ_HOLDING, registers, 2);

    TEST_ASSERT_EQUAL(ModbusTcp::ParseStatus::INCOMPLETE, result.status);
}

void test_decode_float32_low_word_first_matches_the_simulator_vector(void)
{
    // The simulator's register 40000 serves 123.456 as (0xE979, 0x42F6).
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 123.456f,
                             ModbusTcp::decodeFloat32LowWordFirst(0xE979, 0x42F6));
}

void test_decode_float32_low_word_first_keeps_the_sign(void)
{
    // -230.5 is 0xC3668000: an exporting phase reports negative power.
    TEST_ASSERT_EQUAL_FLOAT(-230.5f, ModbusTcp::decodeFloat32LowWordFirst(0x8000, 0xC366));
}

void test_decode_float32_low_word_first_passes_nan_through(void)
{
    // Quiet NaN 0x7FC00000; the register map, not the framing, rejects it.
    TEST_ASSERT_TRUE(isnan(ModbusTcp::decodeFloat32LowWordFirst(0x0000, 0x7FC0)));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_build_read_request_matches_the_wire_bytes);
    RUN_TEST(test_build_read_request_rejects_a_small_buffer);
    RUN_TEST(test_build_read_request_rejects_counts_outside_the_protocol_limit);
    RUN_TEST(test_remaining_bytes_after_header_excludes_the_unit_id);
    RUN_TEST(test_remaining_bytes_after_header_accepts_the_largest_read_response);
    RUN_TEST(test_remaining_bytes_after_header_rejects_a_length_past_the_largest_response);
    RUN_TEST(test_remaining_bytes_after_header_rejects_the_widest_length_field);
    RUN_TEST(test_parse_rejects_a_null_registers_buffer);
    RUN_TEST(test_parse_valid_response_fills_the_registers);
    RUN_TEST(test_parse_rejects_a_different_transaction_id);
    RUN_TEST(test_parse_rejects_a_nonzero_protocol_id);
    RUN_TEST(test_parse_rejects_a_different_function);
    RUN_TEST(test_parse_reports_an_exception_response_and_its_code);
    RUN_TEST(test_parse_rejects_a_frame_shorter_than_a_pdu);
    RUN_TEST(test_parse_rejects_a_truncated_data_section);
    RUN_TEST(test_parse_rejects_a_byte_count_that_disagrees_with_the_frame);
    RUN_TEST(test_parse_rejects_an_odd_byte_count);
    RUN_TEST(test_parse_rejects_an_mbap_length_that_disagrees_with_the_frame);
    RUN_TEST(test_parse_rejects_more_registers_than_the_buffer_holds);
    RUN_TEST(test_parse_rejects_fewer_registers_than_requested);
    RUN_TEST(test_parse_rejects_a_different_unit_id);
    RUN_TEST(test_parse_rejects_a_null_frame);
    RUN_TEST(test_decode_float32_low_word_first_matches_the_simulator_vector);
    RUN_TEST(test_decode_float32_low_word_first_keeps_the_sign);
    RUN_TEST(test_decode_float32_low_word_first_passes_nan_through);
    return UNITY_END();
}
