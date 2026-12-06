#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Pure naming and retention rules for the SD measurement history.
 *
 * Kept free of SD/FS calls so the rules run under env:native. Files live in
 * HISTORY_DIR: one `YYYY-MM-DD.jsonl` per UTC day once the clock is synced,
 * and one `boot-<count>.jsonl` per boot before that, since a boot-relative
 * time cannot name a day.
 */
namespace HistoryNaming
{
    /** Directory holding every history file, without a trailing slash. */
    constexpr const char *HISTORY_DIR = "/history";

    /** Fits "/history/boot-4294967295.jsonl" plus the terminator, with room to spare. */
    constexpr size_t PATH_BUFFER_SIZE = 40;

    struct CivilDate
    {
        int32_t year;
        uint8_t month; // 1..12
        uint8_t day;   // 1..31
    };

    /**
     * @brief UTC calendar date of a Unix epoch, by pure integer arithmetic
     *        (no gmtime/timegm, so it behaves the same on host and device).
     */
    CivilDate civilDateFromEpoch(uint32_t epochSeconds);

    /**
     * @brief Builds the history file path for one record.
     * @return false (and an empty string when outSize > 0) if out is too small.
     */
    bool formatHistoryPath(bool isClockSynced, uint32_t epochSeconds, uint32_t bootCount, char *out,
                           size_t outSize);

    /** @return The part of path after the last '/', or path itself if it has none. */
    const char *baseName(const char *path);

    /**
     * @brief Picks the history file to delete first when the card runs low.
     *
     * Boot files go first, lowest boot count first: they are undated, so they
     * cannot be placed among the days, and they hold readings the server
     * cannot timestamp anyway. Dated files follow, oldest day first. Names that
     * match neither pattern, and protectedName (the file being written now),
     * are never selected.
     *
     * @param names Base names (no directory), e.g. "2026-12-06.jsonl".
     * @return Index into names, or -1 if nothing is eligible.
     */
    int selectOldestForDeletion(const char *const *names, size_t count, const char *protectedName);
}
