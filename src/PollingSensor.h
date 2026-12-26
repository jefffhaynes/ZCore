#pragma once

#include "Timer.h"

namespace ZCore
{

class PollingSensor
{
public:
    ReturnCode Start()
    {
        if(_timer.IsRunning())
        {
            return ReturnCode::Success;
        }
        
        // make sure when we leave this method, we have a good sample
        auto rc = OnRefresh();
        CHECK_RETURN_CODE(rc);

        return _timer.Start(_period, TimerMode::Repeating);
    }

    ReturnCode Stop()
    {
        return _timer.Stop();
    }

    // Waits for a read that's under way, so not from OnRefresh. A sensor that can be destroyed calls this in its own
    // destructor, since a read could otherwise use members that are already gone.
    ReturnCode StopSync()
    {
        return _timer.StopSync();
    }

protected:
    constexpr PollingSensor(TimeSpan period) : 
        _timer(HandlerContext::SystemWorkQueue), _period(period)
    {
        // Nobody else subscribes to it, so there's room.
        (void) _timer.Expired.Subscribe(OnExpired, this);
    }

    virtual ReturnCode OnRefresh() = 0;

private:
    Timer _timer;
    TimeSpan _period;

    static ReturnCode OnExpired(void* context)
    {
        auto* sensor = static_cast<PollingSensor*>(context);
        return sensor->OnRefresh();
    }
};

}
