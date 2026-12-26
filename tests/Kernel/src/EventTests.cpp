#include <zephyr/ztest.h>
#include "Clock.h"
#include "Event.h"
#include "Timer.h"

namespace
{
    constexpr uint32_t First = 1 << 0;
    constexpr uint32_t Second = 1 << 1;
    constexpr uint32_t Third = 1 << 2;

    constexpr TimeSpan Delay = TimeSpan::FromMilliseconds(20);

    ReturnCode PostSecond(void* context)
    {
        static_cast<Event*>(context)->Post(Second);
        return ReturnCode::Success;
    }
}

ZTEST_SUITE(event, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(event, test_wait_takes_any_of_its_flags)
{
    Event event;
    event.Post(Second);

    zassert_equal(event.Wait(false, First | Second), ReturnCode::Success);
    zassert_equal(event.Wait(false, First | Second, Delay), ReturnCode::Success);
}

ZTEST(event, test_wait_says_which_flags_were_set)
{
    Event event;
    event.Post(Second | Third);

    uint32_t set = 0;
    zassert_equal(event.Wait(false, First | Second, set), ReturnCode::Success);
    zassert_equal(set, Second, "Third wasn't asked for");

    zassert_equal(event.Wait(false, Second | Third, set, Delay), ReturnCode::Success);
    zassert_equal(set, Second | Third);
}

ZTEST(event, test_wait_runs_out_with_none_of_its_flags)
{
    Event event;
    event.Post(Third);

    uint32_t set = First;
    auto start = Clock::GetUptime();
    zassert_equal(event.Wait(false, First | Second, set, Delay), ReturnCode::Timeout);
    zassert_true(Clock::GetUptime() - start >= Delay, "didn't wait");
    zassert_equal(set, 0);
}

ZTEST(event, test_reset_forgets_what_was_set_before)
{
    Event event;
    event.Post(First);

    zassert_equal(event.Wait(true, First | Second, Delay), ReturnCode::Timeout);
}

ZTEST(event, test_wait_all_needs_every_flag)
{
    Event event;
    event.Post(First);
    zassert_equal(event.WaitAll(false, First | Second, Delay), ReturnCode::Timeout);

    event.Post(Second);
    zassert_equal(event.WaitAll(false, First | Second, Delay), ReturnCode::Success);
}

ZTEST(event, test_an_infinite_timeout_waits)
{
    Event event;
    Timer timer(HandlerContext::Interrupt);
    zassert_equal(timer.Expired.Subscribe(PostSecond, &event), ReturnCode::Success);
    zassert_equal(timer.Start(Delay), ReturnCode::Success);

    uint32_t set = 0;
    zassert_equal(event.Wait(false, First | Second, set, TimeSpan::PositiveInfinity()), ReturnCode::Success);
    zassert_equal(set, Second);
}
