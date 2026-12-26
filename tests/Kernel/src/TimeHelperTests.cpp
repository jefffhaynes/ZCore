#include <zephyr/ztest.h>
#include "TimeHelper.h"

using namespace ZCore;

ZTEST_SUITE(time_helper, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(time_helper, test_part_of_a_microsecond_rounds_up)
{
    zassert_equal(TimeHelper::ToTimeout(TimeSpan::FromNanoseconds(1)).ticks, K_USEC(1).ticks, "didn't wait at all");
    zassert_equal(TimeHelper::ToTimeout(TimeSpan::FromMicroseconds(1000.5)).ticks, K_USEC(1001).ticks);
}

ZTEST(time_helper, test_whole_times_stay_whole)
{
    zassert_equal(TimeHelper::ToTimeout(TimeSpan::Zero()).ticks, K_NO_WAIT.ticks);

    for(int i = 1; i <= 100000; i++)
    {
        zassert_equal(TimeHelper::ToTimeout(TimeSpan::FromMicroseconds(i)).ticks, K_USEC(i).ticks, "%d us", i);
        zassert_equal(TimeHelper::ToTimeout(TimeSpan::FromMilliseconds(i)).ticks, K_MSEC(i).ticks, "%d ms", i);
    }
}
