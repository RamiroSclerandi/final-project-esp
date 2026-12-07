#pragma once

class IHistoryLog;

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
}
