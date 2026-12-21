// HexRecordBuffer over the real LittleFsBuffer and the in-memory LittleFS fake:
// binary LoRaWAN records must survive the newline-framed local buffer intact.
#include <unity.h>

#include <cstring>
#include <string>

#include <LittleFS.h>

#include "storage/HexRecordBuffer.h"
#include "storage/LittleFsBuffer.h"

namespace
{
    // The LoRaWAN uplink budget, as main.cpp passes it.
    constexpr size_t RECORD_LIMIT = 51;

    // Holds both bytes the text framing cannot carry: a NUL and a newline.
    const uint8_t BINARY_RECORD[] = {0x01, 0x00, 0x0A, 0xFF, 0x0A, 0x00, 0x7E};

    std::string recordsFile()
    {
        File file = LittleFS.open("/buffer.jsonl", FILE_READ);
        std::string content;
        while (file && file.available())
        {
            content.push_back((char)file.read());
        }
        file.close();
        return content;
    }

    void appendRawLine(LittleFsBuffer &buffer, const char *text)
    {
        buffer.append((const uint8_t *)text, std::strlen(text));
    }
}

void setUp()
{
    LittleFS.format();
}

void tearDown() {}

void test_binary_record_round_trips_through_the_text_buffer(void)
{
    LittleFsBuffer inner;
    HexRecordBuffer buffer(inner, RECORD_LIMIT);
    TEST_ASSERT_TRUE(buffer.begin());

    TEST_ASSERT_TRUE(buffer.append(BINARY_RECORD, sizeof(BINARY_RECORD)));

    uint8_t out[HexRecordBuffer::MAX_RECORD_BYTES] = {};
    TEST_ASSERT_EQUAL_UINT32(1, buffer.pendingCount());
    TEST_ASSERT_EQUAL(sizeof(BINARY_RECORD), buffer.peekOldest(out, sizeof(out)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(BINARY_RECORD, out, sizeof(BINARY_RECORD));
}

void test_record_is_stored_as_one_hex_line(void)
{
    LittleFsBuffer inner;
    HexRecordBuffer buffer(inner, RECORD_LIMIT);
    TEST_ASSERT_TRUE(buffer.begin());

    buffer.append(BINARY_RECORD, sizeof(BINARY_RECORD));

    TEST_ASSERT_EQUAL_STRING("01000AFF0A007E\n", recordsFile().c_str());
}

void test_records_come_out_in_fifo_order(void)
{
    LittleFsBuffer inner;
    HexRecordBuffer buffer(inner, RECORD_LIMIT);
    TEST_ASSERT_TRUE(buffer.begin());
    const uint8_t first[] = {0x0A};
    const uint8_t second[] = {0x00, 0x01};
    buffer.append(first, sizeof(first));
    buffer.append(second, sizeof(second));

    uint8_t out[HexRecordBuffer::MAX_RECORD_BYTES] = {};
    TEST_ASSERT_EQUAL(1, buffer.peekOldest(out, sizeof(out)));
    TEST_ASSERT_EQUAL_HEX8(0x0A, out[0]);
    TEST_ASSERT_TRUE(buffer.dropOldest());
    TEST_ASSERT_EQUAL(2, buffer.peekOldest(out, sizeof(out)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(second, out, sizeof(second));
    TEST_ASSERT_TRUE(buffer.dropOldest());

    TEST_ASSERT_FALSE(buffer.hasPending());
    TEST_ASSERT_EQUAL(0, buffer.peekOldest(out, sizeof(out)));
}

void test_rejects_empty_and_oversized_records(void)
{
    LittleFsBuffer inner;
    HexRecordBuffer buffer(inner, RECORD_LIMIT);
    TEST_ASSERT_TRUE(buffer.begin());
    uint8_t tooLong[RECORD_LIMIT + 1] = {};

    TEST_ASSERT_FALSE(buffer.append(BINARY_RECORD, 0));
    TEST_ASSERT_FALSE(buffer.append(tooLong, sizeof(tooLong)));
    TEST_ASSERT_EQUAL_UINT32(0, buffer.pendingCount());
}

void test_record_that_does_not_fit_out_is_kept(void)
{
    LittleFsBuffer inner;
    HexRecordBuffer buffer(inner, RECORD_LIMIT);
    TEST_ASSERT_TRUE(buffer.begin());
    buffer.append(BINARY_RECORD, sizeof(BINARY_RECORD));

    uint8_t small[sizeof(BINARY_RECORD) - 1] = {};
    TEST_ASSERT_EQUAL(0, buffer.peekOldest(small, sizeof(small)));

    TEST_ASSERT_EQUAL_UINT32(1, buffer.pendingCount());
    TEST_ASSERT_EQUAL_UINT32(0, buffer.droppedCount());
}

void test_non_hex_lines_are_dropped_and_counted_before_the_next_valid_record(void)
{
    LittleFsBuffer inner;
    HexRecordBuffer buffer(inner, RECORD_LIMIT);
    TEST_ASSERT_TRUE(buffer.begin());
    appendRawLine(inner, "{\"v\":1}"); // JSON left over from WiFi
    appendRawLine(inner, "0A0");       // odd length: a partial write
    buffer.append(BINARY_RECORD, sizeof(BINARY_RECORD));

    uint8_t out[HexRecordBuffer::MAX_RECORD_BYTES] = {};
    TEST_ASSERT_EQUAL(sizeof(BINARY_RECORD), buffer.peekOldest(out, sizeof(out)));

    TEST_ASSERT_EQUAL_HEX8_ARRAY(BINARY_RECORD, out, sizeof(BINARY_RECORD));
    TEST_ASSERT_EQUAL_UINT32(1, buffer.pendingCount());
    TEST_ASSERT_EQUAL_UINT32(2, buffer.droppedCount());
}

void test_valid_hex_longer_than_the_limit_is_dropped_and_counted(void)
{
    LittleFsBuffer inner;
    HexRecordBuffer buffer(inner, RECORD_LIMIT);
    TEST_ASSERT_TRUE(buffer.begin());
    // Two records glued by a power cut: valid hex, but no transport accepts it.
    const std::string glued((RECORD_LIMIT + 1) * 2, 'A');
    appendRawLine(inner, glued.c_str());
    buffer.append(BINARY_RECORD, sizeof(BINARY_RECORD));

    uint8_t out[HexRecordBuffer::MAX_RECORD_BYTES] = {};
    TEST_ASSERT_EQUAL(sizeof(BINARY_RECORD), buffer.peekOldest(out, sizeof(out)));

    TEST_ASSERT_EQUAL_HEX8_ARRAY(BINARY_RECORD, out, sizeof(BINARY_RECORD));
    TEST_ASSERT_EQUAL_UINT32(1, buffer.pendingCount());
    TEST_ASSERT_EQUAL_UINT32(1, buffer.droppedCount());
}

void test_reports_the_inner_store_state(void)
{
    LittleFsBuffer inner;
    HexRecordBuffer buffer(inner, RECORD_LIMIT);
    TEST_ASSERT_TRUE(buffer.begin());

    buffer.recordEmittedLoss();

    TEST_ASSERT_EQUAL_STRING("littlefs", buffer.kind());
    TEST_ASSERT_EQUAL_UINT32(1, buffer.droppedCount());
    TEST_ASSERT_EQUAL_UINT8(inner.usedPercent(), buffer.usedPercent());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_binary_record_round_trips_through_the_text_buffer);
    RUN_TEST(test_record_is_stored_as_one_hex_line);
    RUN_TEST(test_records_come_out_in_fifo_order);
    RUN_TEST(test_rejects_empty_and_oversized_records);
    RUN_TEST(test_record_that_does_not_fit_out_is_kept);
    RUN_TEST(test_non_hex_lines_are_dropped_and_counted_before_the_next_valid_record);
    RUN_TEST(test_valid_hex_longer_than_the_limit_is_dropped_and_counted);
    RUN_TEST(test_reports_the_inner_store_state);
    return UNITY_END();
}
