#pragma once

#include "codec/IPayloadCodec.h"

/**
 * @brief Encodes the XIAO node's EMpro channels as a fixed binary LoRaWAN uplink.
 *
 * Every field has a fixed offset, so no names or units travel over the air.
 * Integers are big-endian; signed ones are two's complement.
 *
 *   offset size field
 *        0    1 format version (FORMAT_VERSION)
 *        1    2 boot count, low 16 bits
 *        3    2 sequence, low 16 bits
 *        5    4 acquisition time, Unix seconds (0 = clock not synced)
 *        9    1 readings lost since boot, 255 = 255 or more
 *       10    2 validity mask: bit n set = the n-th channel below is valid
 *       12 6x 2 bits 0-5: voltage L1, L2, L3, L12, L23, L31, 0.1 V
 *       24 3x 3 bits 6-8: current L1, L2, L3, 0.01 A
 *       33    2 bit 9: frequency, 0.01 Hz
 *       35    3 bit 10: total active power, signed, 0.001 kW
 *       38    4 bit 11: total active energy, 0.01 kWh
 *
 * The ingest worker decodes this layout: any change needs a new FORMAT_VERSION.
 * A channel that failed, is absent or does not fit its field has its mask bit
 * clear and its bytes at zero. Channels outside this table, such as a barometer
 * on the same node, are not sent.
 */
class CompactBinaryCodec : public IPayloadCodec
{
public:
    static constexpr uint8_t FORMAT_VERSION = 1;
    static constexpr size_t MESSAGE_BYTES = 42;

    size_t encode(const MeasurementAccumulator &readings, const PayloadMeta &meta, uint8_t *out,
                  size_t outSize) const override;

    const char *name() const override;
};
