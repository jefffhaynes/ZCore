#pragma once

// What RealTimeTransfer uses of SEGGER's header.
#define SEGGER_RTT_MODE_NO_BLOCK_SKIP 0

extern "C"
{
    int SEGGER_RTT_ConfigUpBuffer(unsigned channel, const char* name, void* buffer, unsigned length, unsigned flags);
    int SEGGER_RTT_ConfigDownBuffer(unsigned channel, const char* name, void* buffer, unsigned length, unsigned flags);
    unsigned SEGGER_RTT_Write(unsigned channel, const void* data, unsigned length);
    unsigned SEGGER_RTT_Read(unsigned channel, void* data, unsigned length);
}
