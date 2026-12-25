#pragma once

#include <zephyr/kernel.h>
#include "TimeSpan.h"
#include "TimeHelper.h"

class Event
{
public:
    Event()
    {
        k_event_init(&_event);
    }

    // Threads wait on this object's own queue, so posting to a copy would wake none of them.
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
    Event(Event&&) = delete;
    Event& operator=(Event&&) = delete;

    void Post(uint32_t flags)
    {
        k_event_post(&_event, flags);
    }

    void Set(uint32_t flags)
    {
        k_event_set(&_event, flags);
    }

    void Clear(uint32_t flags)
    {
        k_event_clear(&_event, flags);
    }

    // Waits for any of the flags. `set` gets those that were, or 0 on Timeout. With reset, what was set
    // before the wait doesn't count.
    ReturnCode Wait(bool reset, uint32_t flags, uint32_t& set, TimeSpan timeout)
    {
        return Wait(reset, flags, set, TimeHelper::ToTimeout(timeout));
    }

    ReturnCode Wait(bool reset, uint32_t flags, uint32_t& set)
    {
        return Wait(reset, flags, set, TimeHelper::Forever());
    }

    ReturnCode Wait(bool reset, uint32_t flags, TimeSpan timeout)
    {
        uint32_t set = 0;
        return Wait(reset, flags, set, timeout);
    }

    ReturnCode Wait(bool reset, uint32_t flags)
    {
        uint32_t set = 0;
        return Wait(reset, flags, set);
    }

    // Waits for every one of the flags.
    ReturnCode WaitAll(bool reset, uint32_t flags, TimeSpan timeout)
    {
        auto result = k_event_wait_all(&_event, flags, reset, TimeHelper::ToTimeout(timeout));
        return result == flags ? ReturnCode::Success : ReturnCode::Timeout;
    }

    ReturnCode WaitAll(bool reset, uint32_t flags)
    {
        auto result = k_event_wait_all(&_event, flags, reset, TimeHelper::Forever());
        return result == flags ? ReturnCode::Success : ReturnCode::Timeout;
    }

private:
    struct k_event _event;

    ReturnCode Wait(bool reset, uint32_t flags, uint32_t& set, k_timeout_t timeout)
    {
        set = k_event_wait(&_event, flags, reset, timeout);
        return set != 0 ? ReturnCode::Success : ReturnCode::Timeout;
    }
};
