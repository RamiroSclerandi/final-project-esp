#pragma once

#include "sensors/RegisterMap.h"

namespace Meters
{
    /**
     * @brief Phoenix Contact EMpro (EEM-MA770-PN) over Modbus TCP: 12 channels
     *        from two reads per cycle (instantaneous values, energy counters).
     */
    extern const MeterMap EMPRO;
}
