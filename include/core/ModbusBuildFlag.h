#pragma once

// Single source for the DL_ENABLE_MODBUS default (the build itself sets it
// explicitly via platformio.ini's build_flags). Included by every call site
// that branches on the flag — main.cpp and Provisioning.cpp — so the
// fallback used when neither sets it cannot drift between them.
//
// Off by default: only a board that wires a meter link (the XIAO with its
// W5500) turns it on, and boards/<board>/BoardPins.h rejects it elsewhere.
#ifndef DL_ENABLE_MODBUS
#define DL_ENABLE_MODBUS 0
#endif
