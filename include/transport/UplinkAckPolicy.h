#pragma once

#include <stdint.h>

/**
 * @brief Decides which uplinks ask for an acknowledgement and when the session
 *        is considered dead.
 *
 * Acknowledging every uplink would keep the shared half-duplex gateway busy
 * transmitting, so only a sample asks. Once one is missed, every following
 * uplink asks until the link is proven alive or given up on.
 */
class UplinkAckPolicy
{
public:
    static constexpr uint8_t CONFIRM_EVERY = 12;
    static constexpr uint8_t MAX_MISSED_ACKS = 4;

    bool shouldConfirm() const
    {
        return _missedAcks > 0 || _unconfirmedInARow >= CONFIRM_EVERY - 1;
    }

    void recordUnconfirmed() { _unconfirmedInARow++; }

    void recordAck()
    {
        _unconfirmedInARow = 0;
        _missedAcks = 0;
    }

    void recordMissedAck() { _missedAcks++; }

    bool isRejoinDue() const { return _missedAcks >= MAX_MISSED_ACKS; }

    /** @brief Starts over for a new session, whose first uplink asks at once. */
    void reset()
    {
        _unconfirmedInARow = CONFIRM_EVERY - 1;
        _missedAcks = 0;
    }

private:
    uint8_t _unconfirmedInARow = CONFIRM_EVERY - 1;
    uint8_t _missedAcks = 0;
};
