#include "board/Board.h"

#include "BoardPins.h"
#include "storage/SdHistoryLog.h"

static SdHistoryLog sdHistoryLog(SD_CS_PIN, SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN);

const char *Board::name()
{
    return BOARD_NAME;
}

SdHistoryLog *Board::historyLog()
{
    return &sdHistoryLog;
}
