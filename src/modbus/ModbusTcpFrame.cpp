#include "modbus/ModbusTcpFrame.h"

#include <string.h>

namespace
{
    // Offsets inside a response frame.
    constexpr size_t UNIT_ID_OFFSET = 6;
    constexpr size_t FUNCTION_OFFSET = 7;
    constexpr size_t BYTE_COUNT_OFFSET = 8;
    constexpr size_t DATA_OFFSET = 9;

    uint16_t readBigEndian16(const uint8_t *data)
    {
        return (uint16_t)((data[0] << 8) | data[1]);
    }

    void writeBigEndian16(uint8_t *data, uint16_t value)
    {
        data[0] = (uint8_t)(value >> 8);
        data[1] = (uint8_t)(value & 0xFF);
    }

    /** Exactly the requested count: more would overflow, fewer answers another request. */
    ModbusTcp::ParseStatus checkRegisterCount(size_t count, size_t expected)
    {
        if (count > expected)
        {
            return ModbusTcp::ParseStatus::TOO_MANY_REGISTERS;
        }
        if (count < expected)
        {
            return ModbusTcp::ParseStatus::TOO_FEW_REGISTERS;
        }
        return ModbusTcp::ParseStatus::OK;
    }

    ModbusTcp::ReadResult failure(ModbusTcp::ParseStatus status)
    {
        return {status, 0, 0};
    }

    /** Checks the MBAP header: transaction, protocol and a length matching the frame. */
    ModbusTcp::ParseStatus checkHeader(const uint8_t *frame, size_t frameSize,
                                       uint16_t expectedTransactionId)
    {
        if (readBigEndian16(&frame[0]) != expectedTransactionId)
        {
            return ModbusTcp::ParseStatus::WRONG_TRANSACTION;
        }
        if (readBigEndian16(&frame[2]) != 0)
        {
            return ModbusTcp::ParseStatus::WRONG_PROTOCOL;
        }
        // The length field covers the unit id and the PDU, i.e. everything after byte 6.
        if (readBigEndian16(&frame[4]) != frameSize - (ModbusTcp::MBAP_HEADER_SIZE - 1))
        {
            return ModbusTcp::ParseStatus::WRONG_LENGTH;
        }
        return ModbusTcp::ParseStatus::OK;
    }
}

size_t ModbusTcp::buildReadRequest(uint16_t transactionId, uint8_t unitId, uint8_t functionCode,
                                   uint16_t address, uint16_t count, uint8_t *out, size_t outSize)
{
    if (out == nullptr || outSize < READ_REQUEST_SIZE || count == 0 || count > MAX_READ_REGISTERS)
    {
        return 0;
    }
    writeBigEndian16(&out[0], transactionId);
    writeBigEndian16(&out[2], 0); // protocol id: always 0 for Modbus
    writeBigEndian16(&out[4], 6); // unit id + function + address + count
    out[6] = unitId;
    out[7] = functionCode;
    writeBigEndian16(&out[8], address);
    writeBigEndian16(&out[10], count);
    return READ_REQUEST_SIZE;
}

size_t ModbusTcp::remainingBytesAfterHeader(const uint8_t *header)
{
    const uint16_t length = readBigEndian16(&header[4]);
    if (length == 0 || length - 1 > MAX_READ_RESPONSE_SIZE - MBAP_HEADER_SIZE)
    {
        return 0;
    }
    return (size_t)(length - 1);
}

ModbusTcp::ReadResult ModbusTcp::parseReadResponse(const uint8_t *frame, size_t frameSize,
                                                   uint16_t expectedTransactionId,
                                                   uint8_t expectedUnitId, uint8_t expectedFunction,
                                                   uint16_t *registers, size_t expectedRegisters)
{
    // The shortest meaningful PDU is an exception: function + code.
    if (frame == nullptr || frameSize < DATA_OFFSET)
    {
        return failure(ParseStatus::INCOMPLETE);
    }
    const ParseStatus headerStatus = checkHeader(frame, frameSize, expectedTransactionId);
    if (headerStatus != ParseStatus::OK)
    {
        return failure(headerStatus);
    }

    // Over a gateway, another unit's answer would be well formed but not ours.
    if (frame[UNIT_ID_OFFSET] != expectedUnitId)
    {
        return failure(ParseStatus::WRONG_UNIT);
    }

    const uint8_t function = frame[FUNCTION_OFFSET];
    if (function == (uint8_t)(expectedFunction | EXCEPTION_FLAG))
    {
        return {ParseStatus::EXCEPTION, frame[BYTE_COUNT_OFFSET], 0};
    }
    if (function != expectedFunction)
    {
        return failure(ParseStatus::WRONG_FUNCTION);
    }

    const size_t byteCount = frame[BYTE_COUNT_OFFSET];
    if (byteCount % 2 != 0 || frameSize != DATA_OFFSET + byteCount)
    {
        return failure(ParseStatus::WRONG_LENGTH);
    }
    const size_t count = byteCount / 2;
    if (registers == nullptr)
    {
        return failure(ParseStatus::INVALID_ARGUMENT);
    }
    const ParseStatus countStatus = checkRegisterCount(count, expectedRegisters);
    if (countStatus != ParseStatus::OK)
    {
        return failure(countStatus);
    }

    for (size_t i = 0; i < count; i++)
    {
        registers[i] = readBigEndian16(&frame[DATA_OFFSET + i * 2]);
    }
    return {ParseStatus::OK, 0, (uint16_t)count};
}

float ModbusTcp::decodeFloat32LowWordFirst(uint16_t lowWord, uint16_t highWord)
{
    const uint32_t bits = ((uint32_t)highWord << 16) | lowWord;
    float value;
    // memcpy, not a pointer cast: type punning through a cast is undefined behavior.
    memcpy(&value, &bits, sizeof(value));
    return value;
}
