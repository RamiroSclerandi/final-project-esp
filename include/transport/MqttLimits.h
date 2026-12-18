#pragma once

#include <stddef.h>

/**
 * @brief Size limits of the WiFi/MQTT path, in one place so the transport,
 *        the MQTT client buffer, the in-RAM queue records and the native
 *        payload-size test cannot drift apart. They belong to the transport,
 *        not to the board: every board sends the same message.
 */
namespace MqttLimits
{
    /**
     * Largest datalogger.v1 message the transport accepts, in bytes. Sized
     * from the measured worst case (12 EMpro + 2 BMP280 channels, aggregated
     * window, widest meta: 1851 B, see test_payload_size) plus ~25% headroom,
     * rounded up to a multiple of 256.
     */
    constexpr size_t MAX_PAYLOAD_BYTES = 2560;

    /**
     * PubSubClient buffer: the MQTT fixed header and the topic
     * ("dl/v1/<12-hex id>/data", ~30 B with its length) travel with the payload.
     */
    constexpr size_t CLIENT_BUFFER_BYTES = MAX_PAYLOAD_BYTES + 256;
}
