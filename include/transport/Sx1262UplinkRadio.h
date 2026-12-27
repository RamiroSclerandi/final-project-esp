#pragma once

#include "transport/IUplinkRadio.h"

#include <Preferences.h>
#include <RadioLib.h>

/**
 * @brief SX1262 of the Wio-SX1262 kit, driven by RadioLib: AU915 sub-band 2,
 *        OTAA 1.0.x, fixed data rate.
 *
 * SECURITY: the saved session holds the session keys in plain NVS, with the
 * same exposure as the other stored credentials (see DeviceConfig).
 */
class Sx1262UplinkRadio : public IUplinkRadio
{
public:
    /** RadioLib counts sub-bands from 1; ChirpStack calls this one au915_1. */
    static constexpr uint8_t SUB_BAND = 2;
    /** SF9: the slowest rate that fits the 42-byte uplink in a 400 ms dwell limit. */
    static constexpr uint8_t DATA_RATE = 3;
    static constexpr uint8_t PORT = 1;

    Sx1262UplinkRadio();

    bool begin(const OtaaKeys &keys) override;
    bool join() override;
    bool isJoined() const override;
    void forgetSession() override;
    UplinkResult send(const uint8_t *payload, size_t length, bool isConfirmed) override;
    int lastRssi() const override;

private:
    void restoreSavedState();
    void saveNonces();
    void saveSession();
    bool fixDataRate();
    void logDownlink();

    SX1262 _chip;
    LoRaWANNode _node;
    Preferences _store;
    bool _isJoined = false;
    int _lastRssi = 0;
};
