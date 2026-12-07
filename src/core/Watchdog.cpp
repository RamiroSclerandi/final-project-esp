#include "core/Watchdog.h"

#include <esp_arduino_version.h>
#include <esp_task_wdt.h>
#include <sdkconfig.h>

// The only core-version branch in the firmware: everything else calls Watchdog::begin().
#if ESP_ARDUINO_VERSION_MAJOR >= 3

// Keeps the idle-task monitoring the core's sdkconfig asked for, so
// reconfiguring the timeout does not silently drop or add idle watchdogs.
static uint32_t configuredIdleCoreMask()
{
    uint32_t mask = 0;
#ifdef CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0
    mask |= 1U << 0;
#endif
#ifdef CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1
    mask |= 1U << 1;
#endif
    return mask;
}

bool Watchdog::begin(uint32_t timeoutSeconds)
{
    esp_task_wdt_config_t config = {};
    config.timeout_ms = timeoutSeconds * 1000U;
    config.idle_core_mask = configuredIdleCoreMask();
    config.trigger_panic = true;

    // Core 3.x usually starts the TWDT at boot (CONFIG_ESP_TASK_WDT_INIT);
    // init() would then fail, so reconfigure it and init only if it is not running.
    esp_err_t result = esp_task_wdt_reconfigure(&config);
    if (result == ESP_ERR_INVALID_STATE)
    {
        result = esp_task_wdt_init(&config);
    }
    return result == ESP_OK;
}

#else

bool Watchdog::begin(uint32_t timeoutSeconds)
{
    // Core 2.x init() also updates an already running TWDT.
    return esp_task_wdt_init(timeoutSeconds, true) == ESP_OK;
}

#endif
