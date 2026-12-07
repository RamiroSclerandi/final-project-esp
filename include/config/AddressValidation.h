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

    /** @brief What an address is for, which decides the values it may take. */
    enum class AddressRole : uint8_t
    {
        HOST,    ///< The meter or a W5500 static IP: 0.0.0.0 is not an address.
        MASK,    ///< A contiguous, non-empty subnet mask.
        GATEWAY, ///< Any dotted quad; 0.0.0.0 means "no gateway".
    };

    /**
     * @brief Parses `text` as an address for `role`.
     * @return false when it is not a dotted quad or not valid for the role;
     *         `octets` is written only on success.
     */
    inline bool parseAddress(const char *text, AddressRole role, uint8_t octets[4])
    {
        uint8_t parsed[4];
        if (!parseIpv4(text, parsed))
        {
            return false;
        }
        const bool isZero = (parsed[0] | parsed[1] | parsed[2] | parsed[3]) == 0;
        if ((role == AddressRole::HOST && isZero) ||
            (role == AddressRole::MASK && !isValidSubnetMask(parsed)))
        {
            return false;
        }
        for (uint8_t i = 0; i < 4; i++)
        {
            octets[i] = parsed[i];
        }
        return true;
    }

    /** @brief Outcome of checking the stored W5500 static address set. */
    enum class StaticAddress : uint8_t
    {
        DHCP,            ///< No static IP stored: the interface uses DHCP.
        VALID,           ///< IP and mask valid; gateway empty or valid.
        INVALID_IP,      ///< A static IP is stored but is not a usable host address.
        MISSING_MASK,    ///< A static IP without a mask: never silently fall back to DHCP.
        INVALID_MASK,    ///< Not a dotted quad, or not a contiguous mask.
        INVALID_GATEWAY, ///< A gateway is stored but is not a dotted quad.
    };

    /**
     * @brief Checks a static IP, mask and optional gateway as stored (text,
     *        empty or nullptr when unset). An empty IP means DHCP, whatever
     *        the other two hold.
     */
    inline StaticAddress checkStaticAddress(const char *ip, const char *mask, const char *gateway)
    {
        uint8_t octets[4];
        if (ip == nullptr || ip[0] == '\0')
        {
            return StaticAddress::DHCP;
        }
        if (!parseAddress(ip, AddressRole::HOST, octets))
        {
            return StaticAddress::INVALID_IP;
        }
        if (mask == nullptr || mask[0] == '\0')
        {
            return StaticAddress::MISSING_MASK;
        }
        if (!parseAddress(mask, AddressRole::MASK, octets))
        {
            return StaticAddress::INVALID_MASK;
        }
        const bool hasGateway = gateway != nullptr && gateway[0] != '\0';
        if (hasGateway && !parseAddress(gateway, AddressRole::GATEWAY, octets))
        {
            return StaticAddress::INVALID_GATEWAY;
        }
        return StaticAddress::VALID;
    }

    /** @return What is wrong with a stored static address set, for serial messages. */
    inline const char *describeStaticAddress(StaticAddress result)
    {
        switch (result)
        {
        case StaticAddress::DHCP:
            return "DHCP";
        case StaticAddress::VALID:
            return "IP fija valida";
        case StaticAddress::INVALID_IP:
            return "la IP fija no es valida (opcion f)";
        case StaticAddress::MISSING_MASK:
            return "falta la mascara (opcion g)";
        case StaticAddress::INVALID_MASK:
            return "la mascara no es valida (opcion g)";
        case StaticAddress::INVALID_GATEWAY:
            return "el gateway no es valido (opcion h)";
        }
        return "estado desconocido";
    }
}
