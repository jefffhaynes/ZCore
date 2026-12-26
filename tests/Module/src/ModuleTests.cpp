#include <zephyr/ztest.h>
#include "Debug.h"
#include "EventHandler.h"
#include "InputStream.h"
#include "TimeSpan.h"

using namespace ZCore;

static_assert(__cplusplus == 202002L);
static_assert(EventHandler<>::MaxCallbackCount == 6);

namespace
{
    uint32_t writes = 0;
}

extern "C" unsigned SEGGER_RTT_Write(unsigned, const void*, unsigned length)
{
    writes++;
    return length;
}

ZTEST_SUITE(module, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(module, test_a_silent_debug_writes_nothing)
{
    zassert_equal(Debug::WriteLine("%d", 42), ReturnCode::Success);
    zassert_equal(writes, 0);
}
