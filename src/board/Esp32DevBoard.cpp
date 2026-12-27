#include "board/Board.h"

#include "BoardPins.h"
#include "storage/SdHistoryLog.h"

static SdHistoryLog sdHistoryLog(SD_CS_PIN, SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN);

const char *Board::name()
{
    return BOARD_NAME;
}

IHistoryLog *Board::historyLog()
{
    return &sdHistoryLog;
}

// The RS-485 RTU link was removed with the Circutor template; no meter link here.
IModbusLink *Board::modbusLink()
{
    return nullptr;
}

IUplinkRadio *Board::uplinkRadio()
{
    return nullptr;
}

// WiFi is the only interface on this board.
bool Board::beginNetwork(const DeviceConfig &)
{
    return true;
}

void Board::logNetworkState() {}
