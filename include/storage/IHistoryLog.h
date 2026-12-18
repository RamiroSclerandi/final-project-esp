#pragma once

#include <stddef.h>

/**
 * @brief Append-only measurement history, a backup next to the send queue.
 *
 * main.cpp's historyTask depends only on this, so a board links just the
 * implementation it actually wires (or none: Board::historyLog() is nullptr).
 */
class IHistoryLog
{
public:
    virtual ~IHistoryLog() = default;

    /** @brief Prepares the storage medium. @return true if usable. */
    virtual bool begin() = 0;

    /**
     * @brief Appends line plus '\n' to the file at path.
     * @return false if the medium is unavailable or the write was incomplete.
     */
    virtual bool append(const char *path, const char *line, size_t length) = 0;
};
