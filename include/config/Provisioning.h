#pragma once

#include "config/DeviceConfig.h"

/**
 * @brief One-time interactive setup over the serial console.
 *
 * Runs automatically when the device has never been provisioned. On an already
 * provisioned device it offers a short window to press a key and reopen the
 * menu — that escape hatch matters because a device configured for LoRaWAN
 * cannot be reconfigured over the air: LoRaWAN downlink is too constrained to
 * carry a transport change, and a wrong choice would otherwise brick the node
 * until it is reflashed.
 */
namespace Provisioning
{
    /**
     * How long the boot menu waits for a keypress on an already-set-up device.
     * Longer on native USB: the terminal has to reopen the port after a reset.
     */
#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
    constexpr uint32_t REOPEN_WINDOW_MS = 10000;
    constexpr bool REPEATS_PROMPT = true;
    constexpr bool HAS_MENU_KEY = true;
#else
    constexpr uint32_t REOPEN_WINDOW_MS = 3000;
    constexpr bool REPEATS_PROMPT = false;
    constexpr bool HAS_MENU_KEY = false;
#endif

    /**
     * @brief Run provisioning if needed, then leave the configuration ready.
     *
     * Blocking by design: it runs in setup(), before any task is created, so
     * the device never samples with a half-applied configuration.
     *
     * @param config  Opened DeviceConfig to read and update.
     */
    void runIfNeeded(DeviceConfig &config);

    /**
     * @return true when the operator pressed the menu key on a running node.
     *         Native USB only: noise on a floating UART must not open the menu.
     */
    bool isMenuRequested();

    /** @brief Runs the setup menu until the operator leaves it. Blocks for minutes. */
    void runMenu(DeviceConfig &config);
}
