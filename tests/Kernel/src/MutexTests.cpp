#include <zephyr/ztest.h>
#include "Clock.h"
#include "Mutex.h"
#include "Semaphore.h"
#include "Thread.h"

namespace
{
    constexpr TimeSpan Delay = TimeSpan::FromMilliseconds(20);

    Mutex mutex;
    Semaphore held;
    Semaphore done;

    // Has the mutex until `done` is released.
    ReturnCode Hold()
    {
        auto rc = mutex.Lock();
        CHECK_RETURN_CODE(rc);

        held.Release();

        rc = done.Wait();
        CHECK_RETURN_CODE(rc);

        return mutex.Unlock();
    }
}

ZTEST_SUITE(mutex, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(mutex, test_a_lock_that_runs_out_is_a_timeout)
{
    static Thread<2048> holder(Hold);
    zassert_equal(holder.Start(), ReturnCode::Success);
    zassert_equal(held.Wait(), ReturnCode::Success);

    zassert_equal(mutex.Lock(TimeSpan::Zero()), ReturnCode::Timeout);

    auto start = Clock::GetUptime();
    zassert_equal(mutex.Lock(Delay), ReturnCode::Timeout);
    zassert_true(Clock::GetUptime() - start >= Delay, "didn't wait");

    done.Release();
    zassert_equal(mutex.Lock(TimeSpan::PositiveInfinity()), ReturnCode::Success);
    zassert_equal(mutex.Unlock(), ReturnCode::Success);
    zassert_equal(holder.Join(), ReturnCode::Success);
}
