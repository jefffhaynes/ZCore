#include <new>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "Array.h"
#include "Clock.h"
#include "Timer.h"
#include "TimerStartDelay.h"

using namespace ZCore;

namespace
{
    constexpr TimeSpan Period = TimeSpan::FromMilliseconds(20);
    constexpr TimeSpan HalfPeriod = TimeSpan::FromMilliseconds(10);
    constexpr TimeSpan ManyPeriods = TimeSpan::FromMilliseconds(500);

    WorkQueue<2048> queue;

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
        TimerStartDelay::After = 0;
    }

    struct Listener
    {
        uint32_t Count = 0;
        bool IsInInterrupt = false;
        k_tid_t Thread = nullptr;

        ReturnCode OnExpired()
        {
            Count++;
            IsInInterrupt = k_is_in_isr();
            Thread = k_current_get();
            return ReturnCode::Success;
        }
    };

    void Expire(Timer& timer, Listener& listener)
    {
        zassert_equal(timer.Expired.Subscribe<&Listener::OnExpired>(&listener), ReturnCode::Success);
        zassert_equal(timer.Start(Period), ReturnCode::Success);
        Clock::Sleep(ManyPeriods);
        zassert_equal(listener.Count, 1);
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

ZTEST_SUITE(timer, nullptr, StartQueue, ResetDelay, nullptr, nullptr);

ZTEST(timer, test_single_expires_once)
{
    uint32_t expiries = 0;
    Timer timer(HandlerContext::Interrupt);
    zassert_equal(timer.Expired.Subscribe(Count, &expiries), ReturnCode::Success);

    zassert_equal(timer.Start(Period), ReturnCode::Success);
    zassert_true(timer.IsRunning());

    Clock::Sleep(ManyPeriods);
    zassert_equal(expiries, 1);
    zassert_false(timer.IsRunning());
}

ZTEST(timer, test_expires_in_an_interrupt_or_on_a_work_queue)
{
    Timer direct(HandlerContext::Interrupt);
    Timer scheduled(HandlerContext::SystemWorkQueue);
    Timer queued(queue);
    Timer unspecified;
    Array<Listener, 4> listeners = {};

    Expire(direct, listeners.Get<0>());
    zassert_true(listeners.Get<0>().IsInInterrupt);

    Expire(scheduled, listeners.Get<1>());
    zassert_false(listeners.Get<1>().IsInInterrupt);
    zassert_equal(listeners.Get<1>().Thread, k_work_queue_thread_get(&k_sys_work_q));

    Expire(queued, listeners.Get<2>());
    zassert_false(listeners.Get<2>().IsInInterrupt);
    zassert_not_equal(listeners.Get<2>().Thread, k_work_queue_thread_get(&k_sys_work_q));

    Expire(unspecified, listeners.Get<3>());
    zassert_false(listeners.Get<3>().IsInInterrupt);
    zassert_equal(listeners.Get<3>().Thread, k_work_queue_thread_get(&k_sys_work_q));
}

ZTEST(timer, test_older_forms_expire_where_they_did)
{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    Timer direct(TimerOptions::None);
    Timer scheduled(TimerOptions::Scheduled);
#pragma GCC diagnostic pop
    Array<Listener, 2> listeners = {};

    Expire(direct, listeners.Get<0>());
    zassert_true(listeners.Get<0>().IsInInterrupt);

    Expire(scheduled, listeners.Get<1>());
    zassert_false(listeners.Get<1>().IsInInterrupt);
    zassert_equal(listeners.Get<1>().Thread, k_work_queue_thread_get(&k_sys_work_q));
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

ZTEST(timer, test_starting_again_starts_over_with_the_new_period)
{
    uint32_t expiries = 0;
    Timer timer(HandlerContext::Interrupt);
    zassert_equal(timer.Expired.Subscribe(Count, &expiries), ReturnCode::Success);

    zassert_equal(timer.Start(Period), ReturnCode::Success);
    zassert_equal(timer.Start(ManyPeriods), ReturnCode::Success);
    Clock::Sleep(2 * Period);
    zassert_equal(expiries, 0, "expired when it would have the first time");

    Clock::Sleep(ManyPeriods);
    zassert_equal(expiries, 1);
}

ZTEST(timer, test_isnt_running_if_it_expires_during_start)
{
    uint32_t expiries = 0;
    Timer timer(HandlerContext::Interrupt);
    zassert_equal(timer.Expired.Subscribe(Count, &expiries), ReturnCode::Success);

    TimerStartDelay::After = static_cast<uint32_t>(ManyPeriods.ToMicroseconds());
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
    auto rc = blinker.Blink.Expired.Subscribe<&SlowBlinker::OnBlink>(&blinker);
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
    auto rc = blinker->Blink.Expired.Subscribe<&SlowBlinker::OnBlink>(blinker);
    zassert_equal(rc, ReturnCode::Success);

    zassert_equal(blinker->Blink.Start(Period), ReturnCode::Success);
    Clock::Sleep(Period + HalfPeriod);
    zassert_equal(blinker->Blinks, 1);

    blinker->Blink.~Timer();
    zassert_equal(blinker->Restarted, ReturnCode::InvalidState, "restarted while it was being destroyed");

    Clock::Sleep(ManyPeriods);
    zassert_equal(blinker->Blinks, 1, "expired after it was destroyed");
}

ZTEST(timer, test_stop_sync_ends_a_timer_whose_handler_restarts_it)
{
    SlowBlinker blinker;
    auto rc = blinker.Blink.Expired.Subscribe<&SlowBlinker::OnBlink>(&blinker);
    zassert_equal(rc, ReturnCode::Success);

    zassert_equal(blinker.Blink.Start(Period), ReturnCode::Success);
    Clock::Sleep(Period + HalfPeriod);
    zassert_equal(blinker.Blinks, 1);

    zassert_equal(blinker.Blink.StopSync(), ReturnCode::Success);
    zassert_equal(blinker.Restarted, ReturnCode::InvalidState, "restarted while it was being stopped");
    zassert_false(blinker.Blink.IsRunning());

    Clock::Sleep(ManyPeriods);
    zassert_equal(blinker.Blinks, 1, "expired after the stop");

    zassert_equal(blinker.Blink.Start(Period), ReturnCode::Success);
    Clock::Sleep(ManyPeriods);
    zassert_true(blinker.Blinks > 5, "blinked %u times", blinker.Blinks);
}

ZTEST(timer, test_stop_sync_drops_a_queued_expiry)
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

    zassert_equal(timer.StopSync(), ReturnCode::Success);
    zassert_equal(blocker.Flush(), ReturnCode::Success);
    Clock::Sleep(ManyPeriods);
    zassert_equal(expiries, 0, "expired after the stop");
}

ZTEST(timer, test_stop_sync_of_a_timer_that_expires_in_an_interrupt)
{
    uint32_t expiries = 0;
    Timer timer(HandlerContext::Interrupt);
    zassert_equal(timer.Expired.Subscribe(Count, &expiries), ReturnCode::Success);
    zassert_equal(timer.StopSync(), ReturnCode::Success, "it hasn't been started");

    for(uint32_t run = 0; run < 2; run++)
    {
        expiries = 0;
        zassert_equal(timer.Start(Period, TimerMode::Repeating), ReturnCode::Success);
        Clock::Sleep(ManyPeriods);
        zassert_equal(timer.StopSync(), ReturnCode::Success);
        zassert_true(expiries > 10, "expired %u times", expiries);

        auto expiriesWhenStopped = expiries;
        Clock::Sleep(ManyPeriods);
        zassert_equal(expiries, expiriesWhenStopped, "expired after the stop");
    }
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
