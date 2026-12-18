#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Pure Modbus TCP framing: builds read requests and validates read
 *        responses. No socket and no Arduino dependency, so every malformed
 *        frame a meter or a bad network can produce is testable on the host.
 */
namespace ModbusTcp
{
    /** Transaction id, protocol id, length and unit id. */
    constexpr size_t MBAP_HEADER_SIZE = 7;
    constexpr size_t READ_REQUEST_SIZE = 12;
    constexpr uint8_t EXCEPTION_FLAG = 0x80;

    /** Protocol limit for one FC03/FC04 read. */
    constexpr uint16_t MAX_READ_REGISTERS = 125;

    /** Largest valid read response: MBAP + function + byte count + data. */
    constexpr size_t MAX_READ_RESPONSE_SIZE = MBAP_HEADER_SIZE + 2 + MAX_READ_REGISTERS * 2;

    /** Standard Modbus TCP port, used until another is configured. */
    constexpr uint16_t DEFAULT_PORT = 502;

    enum class ParseStatus : uint8_t
    {
        OK,
        INCOMPLETE,
        WRONG_TRANSACTION,
        WRONG_PROTOCOL,
        WRONG_FUNCTION,
        WRONG_LENGTH,
        TOO_MANY_REGISTERS,
        EXCEPTION,
        INVALID_ARGUMENT,  ///< Caller error: no frame buffer to copy registers into.
        WRONG_UNIT,        ///< Answer from a different unit id than the one asked.
        TOO_FEW_REGISTERS, ///< Fewer registers than requested: an answer to another request.
    };

    struct ReadResult
    {
        ParseStatus status;
        uint8_t exceptionCode; ///< Meaningful only when status is EXCEPTION.
        uint16_t registerCount;
    };

    /**
     * @brief Writes a read request (FC03/FC04) into `out`.
     * @return Bytes written (READ_REQUEST_SIZE), or 0 when `out` is too small
     *         or `count` is outside 1..MAX_READ_REGISTERS.
     */
    size_t buildReadRequest(uint16_t transactionId, uint8_t unitId, uint8_t functionCode,
                            uint16_t address, uint16_t count, uint8_t *out, size_t outSize);

    /**
     * @brief Bytes still to read after a received MBAP header (its length
     *        field counts the unit id, which the header already holds).
     * @return 0 when the frame cannot be a read response: no PDU at all, or a
     *         (peer-controlled) length past MAX_READ_RESPONSE_SIZE. Callers
     *         treat 0 as a bad frame, so a hostile length never sizes a read.
     */
    size_t remainingBytesAfterHeader(const uint8_t *header);

    /**
     * @brief Validates one complete response frame (MBAP + PDU) and copies its
     *        registers into `registers`, which is left untouched on any error.
     *        The answer must carry exactly `expectedRegisters` registers from
     *        `expectedUnitId`; `registers` must hold that many.
     */
    ReadResult parseReadResponse(const uint8_t *frame, size_t frameSize,
                                 uint16_t expectedTransactionId, uint8_t expectedUnitId,
                                 uint8_t expectedFunction, uint16_t *registers,
                                 size_t expectedRegisters);

    /** @brief Decodes a float32 sent low word first (EMpro order). NaN passes through. */
    float decodeFloat32LowWordFirst(uint16_t lowWord, uint16_t highWord);
}
