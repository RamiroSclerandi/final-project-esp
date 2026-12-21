#include "storage/HexRecordBuffer.h"

namespace
{
    constexpr char HEX_DIGITS[] = "0123456789ABCDEF";
    // A pending line can hold at most this many hex characters (plus the
    // terminator the inner peek writes). A longer line is not one of ours.
    constexpr size_t MAX_HEX_CHARS = HexRecordBuffer::MAX_RECORD_BYTES * 2;
    // One per pending record at most; bounds the loop against a corrupt store.
    constexpr uint32_t MAX_SKIPPED_PER_PEEK = 16;

    int nibble(uint8_t c)
    {
        if (c >= '0' && c <= '9')
        {
            return c - '0';
        }
        if (c >= 'A' && c <= 'F')
        {
            return c - 'A' + 10;
        }
        if (c >= 'a' && c <= 'f')
        {
            return c - 'a' + 10;
        }
        return -1;
    }

    /** @return Decoded length, or 0 when `hex` is not a whole hex record. */
    size_t decodeHex(const uint8_t *hex, size_t hexLength, uint8_t *out)
    {
        if (hexLength == 0 || hexLength % 2 != 0 || hexLength > MAX_HEX_CHARS)
        {
            return 0;
        }
        for (size_t i = 0; i < hexLength; i += 2)
        {
            const int high = nibble(hex[i]);
            const int low = nibble(hex[i + 1]);
            if (high < 0 || low < 0)
            {
                return 0;
            }
            out[i / 2] = (uint8_t)((high << 4) | low);
        }
        return hexLength / 2;
    }
}

bool HexRecordBuffer::begin()
{
    return _inner.begin();
}

bool HexRecordBuffer::append(const uint8_t *payload, size_t length)
{
    if (payload == nullptr || length == 0 || length > _maxRecordBytes)
    {
        return false;
    }
    uint8_t hex[MAX_HEX_CHARS];
    for (size_t i = 0; i < length; i++)
    {
        hex[2 * i] = (uint8_t)HEX_DIGITS[payload[i] >> 4];
        hex[2 * i + 1] = (uint8_t)HEX_DIGITS[payload[i] & 0x0F];
    }
    return _inner.append(hex, length * 2);
}

bool HexRecordBuffer::hasPending() const
{
    return _inner.hasPending();
}

size_t HexRecordBuffer::peekOldest(uint8_t *out, size_t outSize)
{
    // Room for one character past the limit, so an over-long line is detected
    // instead of being silently cut to a valid-looking length.
    uint8_t hex[MAX_HEX_CHARS + 2];
    uint8_t decoded[MAX_RECORD_BYTES];

    for (uint32_t skipped = 0; skipped < MAX_SKIPPED_PER_PEEK; skipped++)
    {
        const size_t hexLength = _inner.peekOldest(hex, sizeof(hex));
        if (hexLength == 0)
        {
            return 0;
        }
        const size_t length = decodeHex(hex, hexLength, decoded);
        if (length > 0 && length <= _maxRecordBytes)
        {
            if (out == nullptr || length > outSize)
            {
                return 0;
            }
            for (size_t i = 0; i < length; i++)
            {
                out[i] = decoded[i];
            }
            return length;
        }
        // Not sendable over this transport: discard it, but count the loss.
        if (!_inner.dropOldest())
        {
            return 0;
        }
        _inner.recordEmittedLoss();
    }
    return 0;
}

bool HexRecordBuffer::dropOldest()
{
    return _inner.dropOldest();
}

uint8_t HexRecordBuffer::usedPercent() const
{
    return _inner.usedPercent();
}

uint32_t HexRecordBuffer::pendingCount() const
{
    return _inner.pendingCount();
}

uint32_t HexRecordBuffer::droppedCount() const
{
    return _inner.droppedCount();
}

void HexRecordBuffer::recordEmittedLoss()
{
    _inner.recordEmittedLoss();
}

const char *HexRecordBuffer::kind() const
{
    return _inner.kind();
}
