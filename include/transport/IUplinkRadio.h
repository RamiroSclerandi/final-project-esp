#pragma once

#include <stddef.h>
#include <stdint.h>

/** OTAA identity of the node, as issued by whoever runs the network server. */
struct OtaaKeys
{
    uint64_t devEui;
    uint64_t joinEui;
    uint8_t appKey[16];
};

/** What the radio knows about one uplink after its receive windows closed. */
enum class UplinkResult : uint8_t
{
    SENT,       ///< Transmitted; no acknowledgement was requested.
    ACKED,      ///< The network server acknowledged it.
    MISSED_ACK, ///< Transmitted and acknowledgement requested, but none came back.
    NOT_JOINED, ///< The session is gone; nothing was transmitted.
    FAILED,     ///< The radio refused or could not transmit it.
};

/**
 * @brief A LoRaWAN Class A radio, kept behind an interface so the policy in
 *        LoRaWANTransport is tested on the host and boards without a radio
 *        do not link its driver.
 */
class IUplinkRadio
{
public:
    virtual ~IUplinkRadio() = default;

    /** @brief Starts the chip and restores any saved session. Does not transmit. */
    virtual bool begin(const OtaaKeys &keys) = 0;

    /** @brief Resumes the saved session or runs one join. Blocks for several seconds. */
    virtual bool join() = 0;

    virtual bool isJoined() const = 0;

    /** @brief Drops the session, so the next join() is a new one. */
    virtual void forgetSession() = 0;

    /** @brief Sends one uplink and waits for its receive windows. */
    virtual UplinkResult send(const uint8_t *payload, size_t length, bool isConfirmed) = 0;

    /** @return RSSI in dBm of the last downlink heard, or 0 if none yet. */
    virtual int lastRssi() const = 0;
};
