#include <new>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Clock.h"
#include "Timer.h"

namespace
{
    constexpr TimeSpan Period = TimeSpan::FromMilliseconds(20);
    constexpr TimeSpan HalfPeriod = TimeSpan::FromMilliseconds(10);
    constexpr TimeSpan ManyPeriods = TimeSpan::FromMilliseconds(500);

    WorkQueue<2048> queue;
    uint32_t delayAfterStart;

    ReturnCode Count(void* context)
    {
        (*static_cast<uint32_t*>(context))++;
        return ReturnCode::Success;
    }

    void* StartQueue()
    {
        zassert_equal(queue.Start(), ReturnCode::Success);
        return nullptr;
    }

    void ResetDelay(void*)
    {
        delayAfterStart = 0;
    }

    // Restarts its own timer, as a blinker does, but takes a while about it.
    struct SlowBlinker
    {
        Timer Blink{queue};
        uint32_t Blinks = 0;
        ReturnCode Restarted = ReturnCode::Success;

        ReturnCode OnBlink()
        {
            Blinks++;
            Clock::Sleep(Period);
            Restarted = Blink.Start(Period);
            return ReturnCode::Success;
        }
    };
}

// Linked in place of the kernel's, so that a test can have the timer expire before its caller has gone on.
extern "C" void __real_z_impl_k_timer_start(struct k_timer* timer, k_timeout_t duration, k_timeout_t period);

extern "C" void __wrap_z_impl_k_timer_start(struct k_timer* timer, k_timeout_t duration, k_timeout_t period)
{
    __real_z_impl_k_timer_start(timer, duration, period);

    if(delayAfterStart != 0)
    {
        k_busy_wait(delayAfterStart);
    }
}

ZTEST_SUITE(timer, nullptr, StartQueue, ResetDelay, nullptr, nullptr);

ZTEST(timer, test_single_expires_once)
{
    uint32_t expiries = 0;
    Timer timer;
    zassert_equal(timer.Expired.Subscribe(Count, &expiries), ReturnCode::Success);

    zassert_equal(timer.Start(Period), ReturnCode::Success);
    zassert_true(timer.IsRunning());

    Clock::Sleep(ManyPeriods);
    zassert_equal(expiries, 1);
    zassert_false(timer.IsRunning());
}

ZTEST(timer, test_repeating_expires_until_stopped)
{
    uint32_t expiries = 0;
    Timer timer(queue);
    zassert_equal(timer.Expired.Subscribe(Count, &expiries), ReturnCode::Success);

    zassert_equal(timer.Start(Period, TimerMode::Repeating), ReturnCode::Success);
    Clock::Sleep(ManyPeriods);
    zassert_true(expiries > 10, "expired %u times", expiries);
    zassert_true(timer.IsRunning());

    zassert_equal(timer.Stop(), ReturnCode::Success);
    zassert_false(timer.IsRunning());

    auto expiriesWhenStopped = expiries;
    Clock::Sleep(ManyPeriods);
    zassert_equal(expiries, expiriesWhenStopped, "expired after the stop");
}

ZTEST(timer, test_isnt_running_if_it_expires_during_start)
{
    uint32_t expiries = 0;
    Timer timer;
    zassert_equal(timer.Expired.Subscribe(Count, &expiries), ReturnCode::Success);

    delayAfterStart = static_cast<uint32_t>(ManyPeriods.ToMicroseconds());
    zassert_equal(timer.Start(Period), ReturnCode::Success);

    zassert_equal(expiries, 1);
    zassert_false(timer.IsRunning(), "running after its only expiry");
}

ZTEST(timer, test_stop_drops_a_queued_expiry)
{
    uint32_t expiries = 0;
    Timer timer(queue);
    zassert_equal(timer.Expired.Subscribe(Count, &expiries), ReturnCode::Success);

    Work blocker(&queue);
    auto rc = blocker.Worker.Subscribe([](void*)
    {
        Clock::Sleep(ManyPeriods);
        return ReturnCode::Success;
    });
    zassert_equal(rc, ReturnCode::Success);

    zassert_equal(blocker.Run(), ReturnCode::Success);
    zassert_equal(timer.Start(Period), ReturnCode::Success);
    Clock::Sleep(Period + HalfPeriod);

    zassert_equal(timer.Stop(), ReturnCode::Success);
    zassert_equal(blocker.Flush(), ReturnCode::Success);
    Clock::Sleep(ManyPeriods);
    zassert_equal(expiries, 0, "expired after the stop");
}

ZTEST(timer, test_restarts_from_its_own_handler)
{
    SlowBlinker blinker;
    auto rc = blinker.Blink.Expired.Subscribe<SlowBlinker, &SlowBlinker::OnBlink>(&blinker);
    zassert_equal(rc, ReturnCode::Success);

    zassert_equal(blinker.Blink.Start(Period), ReturnCode::Success);
    Clock::Sleep(ManyPeriods);
    zassert_true(blinker.Blinks > 5, "blinked %u times", blinker.Blinks);
    zassert_equal(blinker.Restarted, ReturnCode::Success);
}

ZTEST(timer, test_destroyed_while_its_handler_restarts_it)
{
    // The memory outlasts the timer, so if it goes on expiring, Blinks goes on counting.
    alignas(SlowBlinker) static uint8_t memory[sizeof(SlowBlinker)];
    auto* blinker = new (memory) SlowBlinker;
    auto rc = blinker->Blink.Expired.Subscribe<SlowBlinker, &SlowBlinker::OnBlink>(blinker);
    zassert_equal(rc, ReturnCode::Success);

    zassert_equal(blinker->Blink.Start(Period), ReturnCode::Success);
    Clock::Sleep(Period + HalfPeriod);
    zassert_equal(blinker->Blinks, 1);

    blinker->Blink.~Timer();
    zassert_equal(blinker->Restarted, ReturnCode::InvalidState, "restarted while it was being destroyed");

    Clock::Sleep(ManyPeriods);
    zassert_equal(blinker->Blinks, 1, "expired after it was destroyed");
}

ZTEST(timer, test_start_needs_its_queue_started)
{
    static WorkQueue<2048> late;
    uint32_t expiries = 0;
    Timer timer(late);
    zassert_equal(timer.Expired.Subscribe(Count, &expiries), ReturnCode::Success);

    zassert_equal(timer.Start(Period), ReturnCode::InvalidState);
    zassert_false(timer.IsRunning());

    zassert_equal(late.Start(), ReturnCode::Success);
    zassert_equal(timer.Start(Period), ReturnCode::Success);
    Clock::Sleep(ManyPeriods);
    zassert_equal(expiries, 1);
}
