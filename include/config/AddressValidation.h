#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Allowlist parsing for network values typed in the provisioning menu.
 *
 * Pure and header-only so the native tests cover exactly what the device runs.
 * Only digits and dots are ever accepted; anything else is rejected rather
 * than repaired, so a typo never becomes a silently different address.
 */
namespace AddressValidation
{
    /**
     * @brief Parses "a.b.c.d" with four 1-3 digit octets in 0..255.
     * @return false for anything else; `octets` is written only on success.
     */
    inline bool parseIpv4(const char *text, uint8_t octets[4])
    {
        if (text == nullptr)
        {
            return false;
        }
        uint8_t parsed[4] = {0, 0, 0, 0};
        uint8_t octet = 0;
        uint16_t value = 0;
        uint8_t digits = 0;
        for (const char *c = text;; c++)
        {
            if (*c >= '0' && *c <= '9')
            {
                value = (uint16_t)(value * 10 + (uint16_t)(*c - '0'));
                if (++digits > 3 || value > 255)
                {
                    return false;
                }
                continue;
            }
            const bool isEnd = *c == '\0';
            if ((*c != '.' && !isEnd) || digits == 0 || octet > 3)
            {
                return false;
            }
            parsed[octet++] = (uint8_t)value;
            if (isEnd)
            {
                break;
            }
            value = 0;
            digits = 0;
        }
        if (octet != 4)
        {
            return false;
        }
        for (uint8_t i = 0; i < 4; i++)
        {
            octets[i] = parsed[i];
        }
        return true;
    }

    /**
     * @brief Parses a TCP port, digits only, in 1..65535.
     * @return false for anything else; `port` is written only on success.
     */
    inline bool parsePort(const char *text, uint16_t *port)
    {
        if (text == nullptr || text[0] == '\0')
        {
            return false;
        }
        uint32_t value = 0;
        for (const char *c = text; *c != '\0'; c++)
        {
            if (*c < '0' || *c > '9')
            {
                return false;
            }
            value = value * 10 + (uint32_t)(*c - '0');
            if (value > 65535)
            {
                return false;
            }
        }
        if (value == 0)
        {
            return false;
        }
        *port = (uint16_t)value;
        return true;
    }

    /** @return true for a non-empty mask whose one bits are all contiguous from the top. */
    inline bool isValidSubnetMask(const uint8_t octets[4])
    {
        const uint32_t mask = ((uint32_t)octets[0] << 24) | ((uint32_t)octets[1] << 16) |
                              ((uint32_t)octets[2] << 8) | octets[3];
        const uint32_t inverted = ~mask;
        // A contiguous mask inverts to 2^k - 1, so adding one leaves no shared bit.
        return mask != 0 && (inverted & (inverted + 1)) == 0;
    }
}
