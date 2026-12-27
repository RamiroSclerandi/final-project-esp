#pragma once

#include "transport/IUplinkRadio.h"

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Allowlist parsing for the OTAA keys typed in the provisioning menu.
 *
 * Exactly the expected number of hex digits, most significant byte first, as
 * ChirpStack shows them. Anything else is rejected rather than repaired.
 */
namespace LoRaWANKeys
{
    constexpr size_t EUI_BYTES = 8;
    constexpr size_t APP_KEY_BYTES = 16;

    /** @return the value of a hex digit, or -1. */
    inline int hexDigit(char c)
    {
        if (c >= '0' && c <= '9')
        {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f')
        {
            return c - 'a' + 10;
        }
        return c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    }

    /** @return true when `text` is exactly `byteCount` bytes in hex. */
    inline bool isHex(const char *text, size_t byteCount)
    {
        if (text == nullptr)
        {
            return false;
        }
        size_t length = 0;
        while (text[length] != '\0')
        {
            if (length >= byteCount * 2 || hexDigit(text[length]) < 0)
            {
                return false;
            }
            length++;
        }
        return length == byteCount * 2;
    }

    inline uint8_t byteAt(const char *text, size_t index)
    {
        return (uint8_t)((hexDigit(text[2 * index]) << 4) | hexDigit(text[2 * index + 1]));
    }

    inline uint64_t euiFrom(const char *text)
    {
        uint64_t value = 0;
        for (size_t i = 0; i < EUI_BYTES; i++)
        {
            value = (value << 8) | byteAt(text, i);
        }
        return value;
    }

    /** @return false when any key is missing or malformed; `out` is written only on success. */
    inline bool parse(const char *devEui, const char *joinEui, const char *appKey, OtaaKeys &out)
    {
        if (!isHex(devEui, EUI_BYTES) || !isHex(joinEui, EUI_BYTES) ||
            !isHex(appKey, APP_KEY_BYTES))
        {
            return false;
        }
        out.devEui = euiFrom(devEui);
        out.joinEui = euiFrom(joinEui);
        for (size_t i = 0; i < APP_KEY_BYTES; i++)
        {
            out.appKey[i] = byteAt(appKey, i);
        }
        return true;
    }
}
