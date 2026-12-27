#pragma once

#include "transport/ConnectionBackoff.h"
#include "transport/ITransport.h"
#include "transport/IUplinkRadio.h"
#include "transport/UplinkAckPolicy.h"

/**
 * @brief LoRaWAN Class A transport: joining, acknowledgement sampling and the
 *        decision to join again. The chip itself is behind IUplinkRadio.
 *
 * Readings that could not be sent are not replayed: AURA stamps a message when
 * it arrives, so a late one would be stored with the wrong time.
 */
class LoRaWANTransport : public ITransport
{
public:
    /**
     * Conservative payload budget: the slowest, longest-range data rates cap the
     * application payload at roughly this many bytes. Encoding against the
     * smallest budget keeps a message valid at every data rate.
     */
    static constexpr size_t MAX_UPLINK_BYTES = 51;

    /**
     * @brief Sets the radio and the OTAA keys, as hex text. Call before begin().
     * @param radio nullptr on a board without one.
     */
    void configure(IUplinkRadio *radio, const char *devEui, const char *joinEui,
                   const char *appKey);

    /** @brief Starts the radio. The join itself runs from poll(), because it blocks. */
    bool begin() override;
    bool isReady() const override;
    void poll() override;
    bool send(const uint8_t *payload, size_t length) override;
    size_t maxPayloadSize() const override;
    int linkQuality() const override;
    uint32_t millisOffline() const override;
    const char *name() const override;
    bool canReplayBacklog() const override;

private:
    bool startRadio();
    void joinNetwork();
    void handleMissedAck();

    IUplinkRadio *_radio = nullptr;
    OtaaKeys _keys = {};
    bool _hasKeys = false;
    bool _isStarted = false;
    ConnectionBackoff _backoff;
    UplinkAckPolicy _ackPolicy;
};
