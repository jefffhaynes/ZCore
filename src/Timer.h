#pragma once

#include <zephyr/kernel.h>
#include "Work.h"
#include "CriticalSection.h"
#include "TimerOptions.h"
#include "TimerMode.h"
#include "TimeSpan.h"
#include "EventHandler.h"
#include "Flags.h"
#include "TimeHelper.h"

class Timer
{
public:
    constexpr Timer(TimerOptions options = TimerOptions::None) : _options(options), _running(false)
    {
    }

    // Scheduled on the given queue instead of the system work queue.
    constexpr explicit Timer(WorkQueueBase& queue) : _options(TimerOptions::Scheduled), _running(false), _work(&queue)
    {
    }

    // The kernel's list of timeouts points at this object while it runs.
    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;
    Timer(Timer&&) = delete;
    Timer& operator=(Timer&&) = delete;

    // Waits for a handler that's running on a work queue, so a handler can't destroy its own timer. If the
    // handler restarts the timer in the meantime, that Start is refused.
    ~Timer()
    {
        _closing = true;

        auto rc = Stop();
        Debug::WriteIfError(rc);

        rc = _work.CancelSync();
        Debug::WriteIfError(rc);
    }

    constexpr ReturnCode Initialize()
    {
        if(IsInitialized())
        {
            return ReturnCode::Success;
        }

        if(IsScheduled())
        {
            auto rc = _work.Initialize();
            CHECK_RETURN_CODE(rc);

            rc = _work.Worker.Subscribe(OnWork, this);
            CHECK_RETURN_CODE(rc);
        }

        k_timer_init(&_timer, OnExpiration, nullptr);
        k_timer_user_data_set(&_timer, this);

        return ReturnCode::Success;
    }

    // InvalidState if the timer is scheduled on a queue that hasn't been started yet, which would drop its
    // expiries. Start the queue first.
    ReturnCode Start(TimeSpan period, TimerMode mode = TimerMode::Single)
    {
        auto rc = Initialize();
        CHECK_RETURN_CODE(rc);

        if(IsScheduled() && !_work.IsQueueStarted())
        {
            return ReturnCode::InvalidState;
        }

        auto timeout = TimeHelper::ToTimeout(period);

        // The kernel's timer and the state here change together, or an expiry could come between them and be
        // taken for one from the wrong run.
        CriticalSection criticalSection;

        if(_closing)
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

    constexpr bool IsRunning() const
    {
        return _running;
    }

    EventHandler<> Expired;

private:
    TimerOptions _options;
    k_timer _timer = {};
    bool _running;
    Work _work;
    uint32_t _generation = 0;
    uint32_t _expiredGeneration = 0;
    bool _closing = false;

    constexpr bool IsInitialized() const
    {
        return _timer.expiry_fn != nullptr;
    }

    constexpr bool IsScheduled() const
    {
        return Flags::HasFlag(_options, TimerOptions::Scheduled);
    }

    // Called with interrupts locked.
    void StopTimer()
    {
        k_timer_stop(&_timer);

        // A scheduled timer's ISR may already have queued an expiry, which would still run after
        // the stop, and a handler that restarts the timer (a blinker) would keep it going. It's
        // left to run and do nothing: cancelling it from inside its own handler would make the
        // kernel refuse every submit, and so the next expiry, until the handler returned.
        _generation++;
        _running = false;
    }

    ReturnCode OnExpiration()
    {
        if(!IsScheduled())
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

    // False if the timer has been stopped or restarted since the expiry.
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

    static ReturnCode OnWork(void* context)
    {
        return (static_cast<Timer*>(context))->OnWork();
    }
};
