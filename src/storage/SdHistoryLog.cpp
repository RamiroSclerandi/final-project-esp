#include "storage/SdHistoryLog.h"

#include <Arduino.h>
#include <SD.h>

#include "storage/HistoryNaming.h"

SdHistoryLog::SdHistoryLog(uint8_t csPin, uint8_t sckPin, uint8_t misoPin, uint8_t mosiPin)
    : spi(VSPI), csPin(csPin), sckPin(sckPin), misoPin(misoPin), mosiPin(mosiPin)
{
}

bool SdHistoryLog::begin()
{
    hasTriedMount = true;
    lastMountAttemptMs = millis();

    spi.begin(sckPin, misoPin, mosiPin, csPin);
    if (!SD.begin(csPin, spi) || SD.cardType() == CARD_NONE)
    {
        SD.end();
        Serial.printf("[SD] Sin tarjeta o no monta — reintento en %lu s.\n",
                      (unsigned long)(MOUNT_RETRY_MS / 1000));
        return false;
    }

    const char *dir = HistoryNaming::HISTORY_DIR;
    if (!SD.exists(dir) && !SD.mkdir(dir))
    {
        Serial.printf("[SD] No se pudo crear %s.\n", dir);
        unmount();
        return false;
    }

    isCardMounted = true;
    // Force a free-space check on the first append after every mount.
    appendsSinceSpaceCheck = SPACE_CHECK_EVERY - 1;
    Serial.printf("[SD] Tarjeta montada: %llu MB, historial en %s.\n",
                  SD.cardSize() / (1024ULL * 1024ULL), dir);
    return true;
}

bool SdHistoryLog::append(const char *path, const char *line, size_t length)
{
    if (!ensureMounted())
    {
        return false;
    }

    if (++appendsSinceSpaceCheck >= SPACE_CHECK_EVERY)
    {
        appendsSinceSpaceCheck = 0;
        for (uint8_t i = 0; i < MAX_DELETIONS_PER_CHECK && hasLowFreeSpace(); i++)
        {
            if (!deleteOldestHistoryFile(path))
            {
                break;
            }
        }
    }

    if (!writeLine(path, line, length))
    {
        // Usually a pulled or failing card: drop the mount and retry later
        // instead of hammering a dead bus on every record.
        Serial.printf("[SD] Fallo la escritura en %s — se desmonta.\n", path);
        unmount();
        return false;
    }
    return true;
}

bool SdHistoryLog::ensureMounted()
{
    if (isCardMounted)
    {
        return true;
    }
    if (hasTriedMount && millis() - lastMountAttemptMs < MOUNT_RETRY_MS)
    {
        return false;
    }
    return begin();
}

void SdHistoryLog::unmount()
{
    SD.end();
    isCardMounted = false;
    verifiedPath[0] = '\0'; // the next card may be a different one
    lastMountAttemptMs = millis();
}

bool SdHistoryLog::hasLowFreeSpace()
{
    const uint64_t total = SD.totalBytes();
    const uint64_t used = SD.usedBytes();
    if (total == 0)
    {
        return false; // the query failed: never delete history on an unknown reading
    }
    const uint64_t freeBytes = total > used ? total - used : 0;
    return freeBytes < FREE_SPACE_MARGIN_BYTES;
}

bool SdHistoryLog::deleteOldestHistoryFile(const char *protectedPath)
{
    File dir = SD.open(HistoryNaming::HISTORY_DIR);
    if (!dir || !dir.isDirectory())
    {
        return false;
    }

    // Streams the directory keeping only the current pick, so memory stays
    // constant however many days the card holds.
    char oldest[HistoryNaming::PATH_BUFFER_SIZE] = "";
    const char *protectedName = HistoryNaming::baseName(protectedPath);
    for (File entry = dir.openNextFile(); entry; entry = dir.openNextFile())
    {
        const char *candidates[2] = {oldest[0] != '\0' ? oldest : nullptr,
                                     HistoryNaming::baseName(entry.name())};
        if (!entry.isDirectory() &&
            HistoryNaming::selectOldestForDeletion(candidates, 2, protectedName) == 1)
        {
            strlcpy(oldest, candidates[1], sizeof(oldest));
        }
        entry.close();
    }
    dir.close();

    if (oldest[0] == '\0')
    {
        return false;
    }

    char victim[HistoryNaming::PATH_BUFFER_SIZE];
    snprintf(victim, sizeof(victim), "%s/%s", HistoryNaming::HISTORY_DIR, oldest);
    const bool isRemoved = SD.remove(victim);
    Serial.printf("[SD] Poco espacio libre — %s %s.\n", isRemoved ? "borrado" : "no se pudo borrar",
                  victim);
    return isRemoved;
}

bool SdHistoryLog::writeLine(const char *path, const char *line, size_t length)
{
    // A line cut short (failed write or power cut) has no '\n'; without a
    // separator the next line would be glued to it and both would be lost.
    const bool needsSeparator = strcmp(path, verifiedPath) != 0 && !endsWithLineBreak(path);
    verifiedPath[0] = '\0';

    File file = SD.open(path, FILE_APPEND);
    if (!file)
    {
        return false;
    }
    size_t expected = length + 1;
    size_t written = 0;
    if (needsSeparator)
    {
        written += file.write((uint8_t)'\n');
        expected++;
    }
    written += file.write((const uint8_t *)line, length);
    written += file.write((uint8_t)'\n');
    file.close(); // close flushes: the line is on the card before the next one starts

    const bool isComplete = written == expected;
    if (isComplete)
    {
        strlcpy(verifiedPath, path, sizeof(verifiedPath));
    }
    return isComplete;
}

bool SdHistoryLog::endsWithLineBreak(const char *path)
{
    File file = SD.open(path, FILE_READ);
    if (!file)
    {
        return true; // no file yet: nothing to separate from
    }
    const size_t size = file.size();
    bool isTerminated = size == 0;
    if (!isTerminated && file.seek(size - 1))
    {
        isTerminated = file.read() == '\n';
    }
    file.close();
    return isTerminated;
}
