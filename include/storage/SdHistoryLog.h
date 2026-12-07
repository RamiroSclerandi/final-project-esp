#pragma once

#include <SPI.h>
#include <stddef.h>
#include <stdint.h>

#include "storage/HistoryNaming.h"
#include "storage/IHistoryLog.h"

/**
 * @brief Append-only measurement history on a micro-SD card (VSPI).
 *
 * A backup, not the send queue: LittleFsBuffer still holds what is pending.
 * Every line is written with open/append/close, so a power cut loses at most
 * the line in flight (verified in experiments/sd_test). A missing or failed
 * card never throws or blocks for long: calls fail, and the mount is retried
 * at most every MOUNT_RETRY_MS.
 *
 * Not thread-safe; owned by a single task (historyTask in main.cpp).
 */
class SdHistoryLog : public IHistoryLog
{
public:
    /** Pause between mount attempts while the card is absent or failed. */
    static constexpr uint32_t MOUNT_RETRY_MS = 30UL * 1000UL;

    /**
     * Free space kept on the card. Far more than the bytes written between
     * two checks (SPACE_CHECK_EVERY records of at most ~1 KB), and negligible
     * on any card of 1 GB or more.
     */
    static constexpr uint64_t FREE_SPACE_MARGIN_BYTES = 16ULL * 1024ULL * 1024ULL;

    /** Free space is queried once per this many appends: f_getfree can be slow. */
    static constexpr uint32_t SPACE_CHECK_EVERY = 32;

    /** Bounds the retention work done in one check, so a write is never stalled for long. */
    static constexpr uint8_t MAX_DELETIONS_PER_CHECK = 4;

    SdHistoryLog(uint8_t csPin, uint8_t sckPin, uint8_t misoPin, uint8_t mosiPin);
    SdHistoryLog(const SdHistoryLog &) = delete;
    SdHistoryLog &operator=(const SdHistoryLog &) = delete;

    /** @brief Mounts the card and creates the history directory. @return true if usable. */
    bool begin() override;

    /**
     * @brief Appends line plus '\n' to the file at path, mounting first if a
     *        retry is due and making room by deleting the oldest history file
     *        when free space is low. path is never deleted.
     * @return false if the card is unavailable or the write was incomplete.
     */
    bool append(const char *path, const char *line, size_t length) override;

    bool isMounted() const { return isCardMounted; }

private:
    bool ensureMounted();
    void unmount();
    bool hasLowFreeSpace();
    bool deleteOldestHistoryFile(const char *protectedPath);
    bool writeLine(const char *path, const char *line, size_t length);
    bool endsWithLineBreak(const char *path);

    SPIClass spi;
    uint8_t csPin;
    uint8_t sckPin;
    uint8_t misoPin;
    uint8_t mosiPin;
    bool isCardMounted = false;
    bool hasTriedMount = false;
    uint32_t lastMountAttemptMs = 0;
    uint32_t appendsSinceSpaceCheck = 0;

    // File whose last byte is known to be '\n' since this mount. Any other
    // path (new day, reboot, remount, failed write) has its tail checked once.
    char verifiedPath[HistoryNaming::PATH_BUFFER_SIZE] = "";
};
