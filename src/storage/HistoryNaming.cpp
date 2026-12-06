#include "storage/HistoryNaming.h"

#include <stdio.h>
#include <string.h>

namespace HistoryNaming
{
    namespace
    {
        constexpr uint32_t SECONDS_PER_DAY = 86400UL;
        constexpr const char *EXTENSION = ".jsonl";
        constexpr const char *BOOT_PREFIX = "boot-";
        constexpr size_t EXTENSION_LENGTH = 6;
        constexpr size_t DATED_NAME_LENGTH = 10 + EXTENSION_LENGTH; // YYYY-MM-DD.jsonl
        constexpr size_t BOOT_DIGITS = 10;                          // uint32_t max width
        constexpr size_t BOOT_NAME_LENGTH = 5 + BOOT_DIGITS + EXTENSION_LENGTH;

        // Lower rank is deleted first; see selectOldestForDeletion().
        enum class FileKind
        {
            Boot = 0,
            Dated = 1,
            Unrelated = 2,
        };

        bool areDigits(const char *text, size_t count)
        {
            for (size_t i = 0; i < count; i++)
            {
                if (text[i] < '0' || text[i] > '9')
                {
                    return false;
                }
            }
            return true;
        }

        bool isDatedName(const char *name, size_t length)
        {
            return length == DATED_NAME_LENGTH && areDigits(name, 4) && name[4] == '-' &&
                   areDigits(name + 5, 2) && name[7] == '-' && areDigits(name + 8, 2) &&
                   strcmp(name + 10, EXTENSION) == 0;
        }

        bool isBootName(const char *name, size_t length)
        {
            return length == BOOT_NAME_LENGTH && strncmp(name, BOOT_PREFIX, 5) == 0 &&
                   areDigits(name + 5, BOOT_DIGITS) &&
                   strcmp(name + 5 + BOOT_DIGITS, EXTENSION) == 0;
        }

        FileKind classifyName(const char *name)
        {
            if (name == nullptr)
            {
                return FileKind::Unrelated;
            }
            const size_t length = strlen(name);
            if (isBootName(name, length))
            {
                return FileKind::Boot;
            }
            return isDatedName(name, length) ? FileKind::Dated : FileKind::Unrelated;
        }
    }

    CivilDate civilDateFromEpoch(uint32_t epochSeconds)
    {
        // Howard Hinnant's days-to-civil algorithm, shifted so the era starts
        // on 0000-03-01 and the leap day falls at the end of the year.
        const int64_t days = epochSeconds / SECONDS_PER_DAY;
        const int64_t z = days + 719468;
        const int64_t era = z / 146097;
        const int64_t dayOfEra = z - era * 146097;
        const int64_t yearOfEra =
            (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
        const int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
        const int64_t shiftedMonth = (5 * dayOfYear + 2) / 153;

        CivilDate date;
        date.day = (uint8_t)(dayOfYear - (153 * shiftedMonth + 2) / 5 + 1);
        date.month = (uint8_t)(shiftedMonth < 10 ? shiftedMonth + 3 : shiftedMonth - 9);
        date.year = (int32_t)(yearOfEra + era * 400 + (date.month <= 2 ? 1 : 0));
        return date;
    }

    bool formatHistoryPath(bool isClockSynced, uint32_t epochSeconds, uint32_t bootCount, char *out,
                           size_t outSize)
    {
        if (out == nullptr || outSize == 0)
        {
            return false;
        }

        int length;
        if (isClockSynced)
        {
            const CivilDate date = civilDateFromEpoch(epochSeconds);
            length = snprintf(out, outSize, "%s/%04ld-%02u-%02u%s", HISTORY_DIR, (long)date.year,
                              (unsigned)date.month, (unsigned)date.day, EXTENSION);
        }
        else
        {
            length = snprintf(out, outSize, "%s/%s%010lu%s", HISTORY_DIR, BOOT_PREFIX,
                              (unsigned long)bootCount, EXTENSION);
        }

        if (length < 0 || (size_t)length >= outSize)
        {
            out[0] = '\0'; // never hand back a truncated path that names another file
            return false;
        }
        return true;
    }

    const char *baseName(const char *path)
    {
        const char *slash = strrchr(path, '/');
        return slash == nullptr ? path : slash + 1;
    }

    int selectOldestForDeletion(const char *const *names, size_t count, const char *protectedName)
    {
        int oldest = -1;
        FileKind oldestKind = FileKind::Unrelated;

        for (size_t i = 0; i < count; i++)
        {
            const FileKind kind = classifyName(names[i]);
            const bool isProtected = protectedName != nullptr && kind != FileKind::Unrelated &&
                                     strcmp(names[i], protectedName) == 0;
            if (kind == FileKind::Unrelated || isProtected)
            {
                continue;
            }

            // Fixed-width names sort lexically in age order within each kind.
            const bool isOlder = oldest < 0 || kind < oldestKind ||
                                 (kind == oldestKind && strcmp(names[i], names[oldest]) < 0);
            if (isOlder)
            {
                oldest = (int)i;
                oldestKind = kind;
            }
        }
        return oldest;
    }
}
