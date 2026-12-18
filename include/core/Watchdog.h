#pragma once

#include <stdint.h>

/**
 * @brief Arms the task watchdog the same way on Arduino-ESP32 core 2.x and
 *        3.x, whose esp_task_wdt_init() signatures differ. Tasks still
 *        subscribe themselves with esp_task_wdt_add() as before.
 */
namespace Watchdog
{
    /**
     * @brief Sets the task watchdog timeout and makes a timeout panic and
     *        reboot the node.
     * @return true if the watchdog is armed with that configuration.
     */
    bool begin(uint32_t timeoutSeconds);
}
