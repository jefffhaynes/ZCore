#include <new>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Clock.h"
#include "Semaphore.h"
#include "Thread.h"

using namespace ZCore;

namespace
{
    constexpr uint32_t StackSize = 2048;
    constexpr TimeSpan Tick = TimeSpan::FromMilliseconds(10);
    constexpr TimeSpan ManyTicks = TimeSpan::FromMilliseconds(200);

    uint32_t runs;

    ReturnCode RunBriefly()
    {
        runs++;
        Clock::Sleep(ManyTicks);
        return ReturnCode::Success;
    }

    ReturnCode CountForever()
    {
        while(true)
        {
            runs++;
            Clock::Sleep(Tick);
        }
    }

    void ResetRuns(void*)
    {
        runs = 0;
    }
}

ZTEST_SUITE(thread, nullptr, nullptr, ResetRuns, nullptr, nullptr);

ZTEST(thread, test_join_gives_what_the_entry_point_returned)
{
    static Thread<StackSize> succeeds([]{ return ReturnCode::Success; });
    static Thread<StackSize, ReturnCode> fails([](ReturnCode code){ return code; });

    zassert_equal(succeeds.Start(), ReturnCode::Success);
    zassert_equal(succeeds.Join(), ReturnCode::Success);

    zassert_equal(fails.Start(ReturnCode::NotFound), ReturnCode::Success);
    zassert_equal(fails.Join(), ReturnCode::NotFound);
    zassert_equal(fails.Join(ManyTicks), ReturnCode::NotFound, "joined again");
}

ZTEST(thread, test_join_needs_a_start)
{
    static Thread<StackSize> thread(RunBriefly);

    zassert_equal(thread.Join(), ReturnCode::InvalidState);
    zassert_equal(thread.Join(ManyTicks), ReturnCode::InvalidState);
}

ZTEST(thread, test_join_that_runs_out_is_a_timeout)
{
    static Thread<StackSize> thread(RunBriefly);

    zassert_equal(thread.Start(), ReturnCode::Success);
    zassert_equal(thread.Join(TimeSpan::Zero()), ReturnCode::Timeout);
    zassert_equal(thread.Join(Tick), ReturnCode::Timeout);
    zassert_equal(thread.Join(TimeSpan::PositiveInfinity()), ReturnCode::Success);
}

ZTEST(thread, test_cant_start_while_running)
{
    static Thread<StackSize> thread(RunBriefly);

    zassert_equal(thread.Start(), ReturnCode::Success);
    zassert_equal(thread.Start(), ReturnCode::InvalidState);
    Clock::Sleep(Tick);
    zassert_equal(thread.Start(), ReturnCode::InvalidState);

    zassert_equal(thread.Join(), ReturnCode::Success);
    zassert_equal(runs, 1);
}

ZTEST(thread, test_starts_again_once_finished)
{
    static Thread<StackSize> thread(RunBriefly);

    for(uint32_t i = 1; i <= 3; i++)
    {
        zassert_equal(thread.Start(), ReturnCode::Success);
        zassert_equal(thread.Join(), ReturnCode::Success);
        zassert_equal(runs, i);
    }
}

ZTEST(thread, test_destroying_it_ends_its_thread)
{
    // The memory outlasts the Thread, so if its thread goes on running, it goes on counting.
    using Counter = Thread<StackSize>;
    alignas(Counter) static uint8_t memory[sizeof(Counter)];
    auto* thread = new (memory) Counter(CountForever);

    zassert_equal(thread->Start(), ReturnCode::Success);
    Clock::Sleep(ManyTicks);
    zassert_true(runs > 5, "ran %u times", runs);

    thread->~Counter();

    auto runsWhenDestroyed = runs;
    Clock::Sleep(ManyTicks);
    zassert_equal(runs, runsWhenDestroyed, "still running");
}
