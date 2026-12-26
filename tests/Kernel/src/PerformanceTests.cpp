#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Clock.h"
#include "Performance.h"

using namespace ZCore;

ZTEST_SUITE(performance, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(performance, test_utilization_is_since_the_last_call)
{
    constexpr TimeSpan Window = TimeSpan::FromSeconds(1);
    constexpr float Tolerance = 0.05f;
    float utilization;

    Clock::Sleep(Window);
    zassert_equal(Performance::GetUtilization(utilization), ReturnCode::Success);

    k_busy_wait(static_cast<uint32_t>(Window.ToMicroseconds()));
    zassert_equal(Performance::GetUtilization(utilization), ReturnCode::Success);
    zassert_within(utilization, 1.0f, Tolerance);

    Clock::Sleep(Window);
    zassert_equal(Performance::GetUtilization(utilization), ReturnCode::Success);
    zassert_within(utilization, 0.0f, Tolerance);

    k_busy_wait(static_cast<uint32_t>(Window.ToMicroseconds()));
    Clock::Sleep(Window);
    zassert_equal(Performance::GetUtilization(utilization), ReturnCode::Success);
    zassert_within(utilization, 0.5f, Tolerance);
}
