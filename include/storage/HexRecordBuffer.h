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
 * A pending line that is not valid hex (a partial write after a power cut, or
 * a JSON record left over from a node switched to LoRaWAN) cannot be sent over
 * this transport, so peekOldest() drops it and counts it as a stored loss.
 */
class HexRecordBuffer : public ILocalBuffer
{
public:
    /** Largest binary record accepted; LoRaWAN uplinks stay well below it. */
    static constexpr size_t MAX_RECORD_BYTES = 64;

    explicit HexRecordBuffer(ILocalBuffer &inner) : _inner(inner) {}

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
};
