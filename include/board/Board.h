#pragma once

class DeviceConfig;
class IHistoryLog;
class IModbusLink;
class IUplinkRadio;

/**
 * @brief Composition seam for what differs between boards beyond pin numbers.
 *
 * Exactly one src/board/<Board>.cpp is linked per env (build_src_filter), so
 * shared code asks the board instead of branching on #ifdef.
 */
namespace Board
{
    /** @brief Board name for the boot banner, e.g. "esp32dev". */
    const char *name();

    /** @brief The board's history log, or nullptr when it has none (no SD card). */
    IHistoryLog *historyLog();

    /** @brief The link the energy meter is read through, or nullptr when the board has none. */
    IModbusLink *modbusLink();

    /** @brief The board's LoRaWAN radio, or nullptr when it has none. */
    IUplinkRadio *uplinkRadio();

    /**
     * @brief Starts the board's own network interface (the W5500 on the XIAO)
     *        and points the meter link at the stored address. Non-blocking:
     *        DHCP completes in the background. A board without one returns true.
     * @return false when the interface hardware did not start.
     */
    bool beginNetwork(const DeviceConfig &config);

    /**
     * @brief Logs, once, which interface is the default route and the board's
     *        interface address, as soon as both it and WiFi are up. Cheap to
     *        call on every network loop; a no-op on a board without one.
     */
    void logNetworkState();
}
