#pragma once

#include <zephyr/kernel.h>
#include "Work.h"
#include "CriticalSection.h"
#include "TimerOptions.h"
#include "TimerMode.h"
#include "HandlerContext.h"
#include "TimeSpan.h"
#include "EventHandler.h"
#include "Flags.h"
#include "TimeHelper.h"

namespace ZCore
{

class Timer
{
public:
    constexpr Timer() : Timer(HandlerContext::SystemWorkQueue)
    {
    }

    constexpr explicit Timer(HandlerContext context) : _isScheduled(context == HandlerContext::SystemWorkQueue)
    {
        // Nobody else subscribes to it, so there's room.
        (void) _work.Worker.Subscribe<&Timer::OnWork>(this);
    }

    [[deprecated("Pass a HandlerContext, or nothing for the system work queue.")]]
    constexpr Timer(TimerOptions options) : Timer(Flags::HasFlag(options, TimerOptions::Scheduled) ?
        HandlerContext::SystemWorkQueue : HandlerContext::Interrupt)
    {
    }

    constexpr explicit Timer(WorkQueueBase& queue) : _isScheduled(true), _work(&queue)
    {
        (void) _work.Worker.Subscribe<&Timer::OnWork>(this);
    }

    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;
    Timer(Timer&&) = delete;
    Timer& operator=(Timer&&) = delete;

    // Waits for a handler that's running on a work queue, so a handler can't destroy its own timer.
    ~Timer()
    {
        auto rc = StopSync();
        Debug::WriteIfError(rc);
    }

    ReturnCode Initialize()
    {
        CriticalSection criticalSection;

        if(IsInitialized())
        {
            return ReturnCode::Success;
        }

        k_timer_init(&_timer, OnExpiration, nullptr);
        k_timer_user_data_set(&_timer, this);

        return ReturnCode::Success;
    }

    // If it's running, starts it over with the new period. InvalidState if its queue hasn't been started yet, which would
    // drop its expiries.
    ReturnCode Start(TimeSpan period, TimerMode mode = TimerMode::Single)
    {
        auto rc = Initialize();
        CHECK_RETURN_CODE(rc);

        if(_isScheduled && !_work.IsQueueStarted())
        {
            return ReturnCode::InvalidState;
        }

        auto timeout = TimeHelper::ToTimeout(period);

        // An expiry between changing the kernel's timer and the state here would be taken for one from the wrong run.
        CriticalSection criticalSection;

        if(_stopping)
        {
            return ReturnCode::InvalidState;
        }

        StopTimer();

        if(mode == TimerMode::Single)
        {
            k_timer_start(&_timer, timeout, TimeHelper::NoWait());
        }
        else
        {
            k_timer_start(&_timer, timeout, timeout);
        }

        _running = true;

        return ReturnCode::Success;
    }

    // Doesn't wait for a handler that's running on a work queue, which can still restart the timer.
    ReturnCode Stop()
    {
        if(!IsInitialized())
        {
            return ReturnCode::Success;
        }

        CriticalSection criticalSection;
        StopTimer();

        return ReturnCode::Success;
    }

    // Waits for a handler that's running, and refuses to let it restart the timer. Not from the handler or an interrupt.
    ReturnCode StopSync()
    {
        {
            CriticalSection criticalSection;

            _stopping = true;

            if(IsInitialized())
            {
                StopTimer();
            }
        }

        auto rc = _work.CancelSync();

        _stopping = false;

        return rc;
    }

    constexpr bool IsRunning() const
    {
        return _running;
    }

    EventHandler<> Expired;

private:
    bool _isScheduled;
    bool _running = false;
    k_timer _timer = {};
    Work _work;
    uint32_t _generation = 0;
    uint32_t _expiredGeneration = 0;
    bool _stopping = false;

    constexpr bool IsInitialized() const
    {
        return _timer.expiry_fn != nullptr;
    }

    // Called with interrupts locked.
    void StopTimer()
    {
        k_timer_stop(&_timer);

        // An expiry that's already queued is left to run and do nothing. Cancelled from inside its own handler, it
        // would have the kernel refuse the next one.
        _generation++;
        _running = false;
    }

    ReturnCode OnExpiration()
    {
        if(!_isScheduled)
        {
            return Expire(_generation);
        }

        _expiredGeneration = _generation;
        return _work.Run();
    }

    ReturnCode OnWork()
    {
        return Expire(_expiredGeneration);
    }

    ReturnCode Expire(uint32_t generation)
    {
        return TryClaim(generation) ? Expired.Invoke() : ReturnCode::Success;
    }

    bool TryClaim(uint32_t generation)
    {
        // A restart in the middle of this would have its own run marked as over.
        CriticalSection criticalSection;

        if(!_running || generation != _generation)
        {
            return false;
        }

        if(_timer.period.ticks == 0)
        {
            // single shot
            _running = false;
        }

        return true;
    }

    static void OnExpiration(k_timer* timer)
    {
        auto* ctx = k_timer_user_data_get(timer);

        // The kernel takes no result.
        (void) static_cast<Timer*>(ctx)->OnExpiration();
    }
};

}
