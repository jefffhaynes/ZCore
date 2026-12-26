#include <zephyr/ztest.h>
#include "RealTimeTransfer.h"

using namespace ZCore;

namespace
{
    // How much room the host has left in the buffer.
    uint32_t room = 0;
    uint32_t written = 0;
}

extern "C"
{
    int SEGGER_RTT_ConfigUpBuffer(unsigned, const char*, void*, unsigned, unsigned)
    {
        return 0;
    }

    int SEGGER_RTT_ConfigDownBuffer(unsigned, const char*, void*, unsigned, unsigned)
    {
        return 0;
    }

    // All or nothing, as SEGGER's does in the mode that skips.
    unsigned SEGGER_RTT_Write(unsigned, const void*, unsigned length)
    {
        if(length > room)
        {
            return 0;
        }

        room -= length;
        written += length;
        return length;
    }

    unsigned SEGGER_RTT_Read(unsigned, void*, unsigned)
    {
        return 0;
    }
}

ZTEST_SUITE(real_time_transfer, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(real_time_transfer, test_what_there_is_no_room_for_is_an_error)
{
    const Array<uint8_t, 100> data = {};

    room = 250;
    zassert_equal(RealTimeTransfer::Send(data), ReturnCode::Success);
    zassert_equal(RealTimeTransfer::Send(data), ReturnCode::Success);
    zassert_equal(RealTimeTransfer::Send(data), ReturnCode::OutOfMemory);
    zassert_equal(written, 200);

    zassert_equal(RealTimeTransfer::Send(data.Take(50)), ReturnCode::Success);
    zassert_equal(RealTimeTransfer::Send(Span<const uint8_t>()), ReturnCode::Success);
    zassert_equal(written, 250);
}
