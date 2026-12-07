#include "board/Board.h"

#include "BoardPins.h"

const char *Board::name()
{
    return BOARD_NAME;
}

// No SD card on this board yet (GPIO 44 is kept free for its CS).
IHistoryLog *Board::historyLog()
{
    return nullptr;
}

IModbusLink *Board::modbusLink()
{
    return nullptr;
}
