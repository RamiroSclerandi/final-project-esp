#pragma once

/**
 * @brief Detects a mismatch between the stored config and the board: the
 *        operator enabled a sensor through provisioning, but this board has
 *        no pin wired for it (its BoardPins.h sets the pin to -1).
 *
 * The same binary logic runs on every board, so a config carried over from
 * another board must not drive a sensor on a pin that does not exist. The
 * NVS flag itself is never touched here — only visibility changes.
 */
namespace SensorWiring
{
    /**
     * @param pin            GPIO the board assigns to the sensor; negative
     *                       when the board does not wire it.
     * @param configEnabled  True when the stored config has the sensor
     *                       marked installed.
     * @return true when the operator needs to be told the sensor will not
     *         run despite being marked installed.
     */
    inline bool isConfiguredButUnwired(int pin, bool configEnabled)
    {
        return configEnabled && pin < 0;
    }
}
