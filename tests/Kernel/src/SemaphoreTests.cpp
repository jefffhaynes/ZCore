#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Semaphore.h"

namespace
{
    constexpr TimeSpan Delay = TimeSpan::FromMilliseconds(20);

    // Takes it until it has to wait.
    uint32_t Drain(Semaphore& semaphore)
    {
        uint32_t count = 0;

        while(semaphore.Wait(Delay) == ReturnCode::Success)
        {
            count++;
        }

        return count;
    }

    void Release(Semaphore& semaphore, uint32_t count)
    {
        for(uint32_t i = 0; i < count; i++)
        {
            semaphore.Release();
        }
    }
}

ZTEST_SUITE(semaphore, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(semaphore, test_starts_empty_with_a_maximum_of_one)
{
    Semaphore semaphore;
    zassert_equal(Drain(semaphore), 0);

    Release(semaphore, 3);
    zassert_equal(Drain(semaphore), 1);
}

ZTEST(semaphore, test_maximum_is_the_count_it_starts_with)
{
    Semaphore semaphore(5);
    zassert_equal(Drain(semaphore), 5);

    Release(semaphore, 7);
    zassert_equal(Drain(semaphore), 5);
}

ZTEST(semaphore, test_keeps_the_maximum_its_given)
{
    Semaphore semaphore(1, 3);
    zassert_equal(Drain(semaphore), 1);

    Release(semaphore, 5);
    zassert_equal(Drain(semaphore), 3);
}

ZTEST(semaphore, test_works_with_a_maximum_that_cant_be)
{
    Semaphore belowCount(5, 2);
    zassert_equal(Drain(belowCount), 5);

    Semaphore zero(0, 0);
    zassert_equal(Drain(zero), 0);
}

ZTEST(semaphore, test_a_wait_that_runs_out_is_a_timeout)
{
    Semaphore semaphore;

    zassert_equal(semaphore.Wait(Delay), ReturnCode::Timeout);
    zassert_equal(semaphore.Wait(TimeSpan::Zero()), ReturnCode::Timeout);
}
