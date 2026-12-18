#include "codec/CompactBinaryCodec.h"

#include "core/DeviceInfo.h"

#include <math.h>
#include <string.h>

namespace
{
    constexpr const char *BAROMETER = "BMP280";
    constexpr const char *METER = "EMPRO";

    /** What one transmit window is reduced to. */
    enum class Reduction : uint8_t
    {
        MEAN,
        LATEST, ///< For counters that only grow: the window's maximum.
    };

    struct Field
    {
        const char *source;
        const char *channel;
        const char *tag;
        uint8_t bytes;
        bool isSigned;
        uint16_t unitsPerOne; ///< Raw steps in one published unit.
        Reduction reduction;
    };

    // Order fixes both the offsets and the mask bits.
    constexpr Field FIELDS[] = {
        {BAROMETER, Channel::TEMPERATURE, Tag::NONE, 2, true, 100, Reduction::MEAN},
        {BAROMETER, Channel::PRESSURE, Tag::NONE, 2, false, 10, Reduction::MEAN},
        {METER, Channel::VOLTAGE, Tag::L1, 2, false, 10, Reduction::MEAN},
        {METER, Channel::VOLTAGE, Tag::L2, 2, false, 10, Reduction::MEAN},
        {METER, Channel::VOLTAGE, Tag::L3, 2, false, 10, Reduction::MEAN},
        {METER, Channel::VOLTAGE, Tag::L12, 2, false, 10, Reduction::MEAN},
        {METER, Channel::VOLTAGE, Tag::L23, 2, false, 10, Reduction::MEAN},
        {METER, Channel::VOLTAGE, Tag::L31, 2, false, 10, Reduction::MEAN},
        {METER, Channel::CURRENT, Tag::L1, 3, false, 100, Reduction::MEAN},
        {METER, Channel::CURRENT, Tag::L2, 3, false, 100, Reduction::MEAN},
        {METER, Channel::CURRENT, Tag::L3, 3, false, 100, Reduction::MEAN},
        {METER, Channel::FREQUENCY, Tag::NONE, 2, false, 100, Reduction::MEAN},
        {METER, Channel::POWER, Tag::TOTAL, 3, true, 1000, Reduction::MEAN},
        {METER, Channel::ACTIVE_ENERGY, Tag::TOTAL, 4, false, 100, Reduction::LATEST},
    };
    constexpr uint8_t FIELD_COUNT = sizeof(FIELDS) / sizeof(FIELDS[0]);
    static_assert(FIELD_COUNT <= 16, "The validity mask has 16 bits");

    void writeBigEndian(uint8_t *out, uint32_t value, uint8_t bytes)
    {
        for (uint8_t i = 0; i < bytes; i++)
        {
            out[i] = (uint8_t)(value >> (8 * (bytes - 1 - i)));
        }
    }

    bool isSame(const char *left, const char *right)
    {
        return strcmp(left != nullptr ? left : "", right) == 0;
    }

    /** @return true with `value` set when the window holds a valid reading for `field`. */
    bool findValue(const MeasurementAccumulator &readings, const Field &field, float *value)
    {
        for (uint8_t i = 0; i < readings.channelCount(); i++)
        {
            const AggregatedChannel reading = readings.channelAt(i);
            if (!isSame(reading.source, field.source) || !isSame(reading.channel, field.channel) ||
                !isSame(reading.tag, field.tag))
            {
                continue;
            }
            *value = field.reduction == Reduction::LATEST ? reading.maximum : reading.value;
            return reading.count > 0;
        }
        return false;
    }

    /** @return false when `value` is not finite or does not fit the field. */
    bool toRaw(const Field &field, float value, uint32_t *raw)
    {
        if (!isfinite(value))
        {
            return false;
        }
        const double scaled = round((double)value * field.unitsPerOne);
        const uint8_t magnitudeBits = (uint8_t)(field.bytes * 8 - (field.isSigned ? 1 : 0));
        const double limit = ldexp(1.0, magnitudeBits);
        if (scaled >= limit || scaled < (field.isSigned ? -limit : 0.0))
        {
            return false;
        }
        *raw = (uint32_t)(int64_t)scaled;
        return true;
    }
}

size_t CompactBinaryCodec::encode(const MeasurementAccumulator &readings, const PayloadMeta &meta,
                                  uint8_t *out, size_t outSize) const
{
    if (out == nullptr || outSize < MESSAGE_BYTES)
    {
        if (out != nullptr && outSize > 0)
        {
            out[0] = 0;
        }
        return 0;
    }

    out[0] = FORMAT_VERSION;
    writeBigEndian(out + 1, meta.bootCount, 2);
    writeBigEndian(out + 3, meta.sequence, 2);
    writeBigEndian(out + 5, DeviceInfo::epochNow(), 4);
    out[9] = (uint8_t)(meta.lostCount < 255 ? meta.lostCount : 255);

    uint16_t validMask = 0;
    size_t offset = 12;
    for (uint8_t i = 0; i < FIELD_COUNT; i++)
    {
        float value = 0.0f;
        uint32_t raw = 0;
        if (findValue(readings, FIELDS[i], &value) && toRaw(FIELDS[i], value, &raw))
        {
            validMask |= (uint16_t)(1U << i);
        }
        writeBigEndian(out + offset, raw, FIELDS[i].bytes);
        offset += FIELDS[i].bytes;
    }
    writeBigEndian(out + 10, validMask, 2);
    return offset;
}

const char *CompactBinaryCodec::name() const
{
    return "compact-v1";
}
