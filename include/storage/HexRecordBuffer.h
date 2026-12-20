#pragma once

#include "storage/ILocalBuffer.h"

/**
 * @brief Stores binary records in a line-based buffer as hexadecimal text.
 *
 * The local buffer frames records with newlines, which suits JSON but not a
 * binary payload: a 0x0A byte would split a LoRaWAN message in two. Wrapping
 * the buffer keeps its file format (one text line per record) for every
 * transport, at the cost of doubling the stored size of binary records.
 *
 * A pending line that is not valid hex, or that decodes to more than the
 * transport accepts (a partial write, two records glued by a power cut, or a
 * JSON record left over from a node switched to LoRaWAN), could never be sent
 * and would stall the replay behind it, so peekOldest() drops it and counts it
 * as a stored loss.
 *
 * Only the WiFi-to-LoRaWAN switch is handled: a node moved back to WiFi sends
 * its leftover hex lines as MQTT payloads, which the worker archives as invalid.
 */
class HexRecordBuffer : public ILocalBuffer
{
public:
    /** Hard cap on the record limit; sizes the stack buffers. */
    static constexpr size_t MAX_RECORD_BYTES = 64;

    /** @param maxRecordBytes Largest record the transport accepts, capped at MAX_RECORD_BYTES. */
    HexRecordBuffer(ILocalBuffer &inner, size_t maxRecordBytes)
        : _inner(inner),
          _maxRecordBytes(maxRecordBytes < MAX_RECORD_BYTES ? maxRecordBytes : MAX_RECORD_BYTES)
    {
    }

    bool begin() override;
    /** @brief Append one binary record; rejects empty or oversized ones. */
    bool append(const uint8_t *payload, size_t length) override;
    bool hasPending() const override;
    /**
     * @brief Decode the oldest valid record into `out`.
     * @return Record length, or 0 when nothing valid is pending or the record
     *         does not fit in `outSize` (it is kept for a larger buffer).
     */
    size_t peekOldest(uint8_t *out, size_t outSize) override;
    bool dropOldest() override;
    uint8_t usedPercent() const override;
    uint32_t pendingCount() const override;
    uint32_t droppedCount() const override;
    void recordEmittedLoss() override;
    const char *kind() const override;

private:
    ILocalBuffer &_inner;
    size_t _maxRecordBytes;
};
