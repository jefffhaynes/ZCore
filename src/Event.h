#pragma once

#include <concepts>
#include <zephyr/kernel.h>
#include "EventReset.h"
#include "ReturnCode.h"
#include "TimeSpan.h"
#include "TimeHelper.h"

namespace ZCore
{

class Event
{
public:
    Event()
    {
        k_event_init(&_event);
    }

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

    ReturnCode Wait(uint32_t flags, uint32_t& set, TimeSpan timeout, EventReset reset = EventReset::None)
    {
        return Wait(flags, set, TimeHelper::ToTimeout(timeout), reset);
    }

    ReturnCode Wait(uint32_t flags, uint32_t& set, EventReset reset = EventReset::None)
    {
        return Wait(flags, set, TimeHelper::Forever(), reset);
    }

    ReturnCode Wait(uint32_t flags, TimeSpan timeout, EventReset reset = EventReset::None)
    {
        uint32_t set = 0;
        return Wait(flags, set, timeout, reset);
    }

    ReturnCode Wait(uint32_t flags, EventReset reset = EventReset::None)
    {
        uint32_t set = 0;
        return Wait(flags, set, reset);
    }

    ReturnCode WaitAll(uint32_t flags, TimeSpan timeout, EventReset reset = EventReset::None)
    {
        return WaitAll(flags, TimeHelper::ToTimeout(timeout), reset);
    }

    ReturnCode WaitAll(uint32_t flags, EventReset reset = EventReset::None)
    {
        return WaitAll(flags, TimeHelper::Forever(), reset);
    }

    // Only for a bool, as flags convert to one. Without these, Wait(true, flags) would compile as Wait(flags, set), so
    // when they go they should be deleted functions.
    template<std::same_as<bool> TReset>
    [[deprecated("Pass the flags first, and EventReset::BeforeWait last in place of true.")]]
    ReturnCode Wait(TReset reset, uint32_t flags, uint32_t& set, TimeSpan timeout)
    {
        return Wait(flags, set, timeout, ToReset(reset));
    }

    template<std::same_as<bool> TReset>
    [[deprecated("Pass the flags first, and EventReset::BeforeWait last in place of true.")]]
    ReturnCode Wait(TReset reset, uint32_t flags, uint32_t& set)
    {
        return Wait(flags, set, ToReset(reset));
    }

    template<std::same_as<bool> TReset>
    [[deprecated("Pass the flags first, and EventReset::BeforeWait last in place of true.")]]
    ReturnCode Wait(TReset reset, uint32_t flags, TimeSpan timeout)
    {
        return Wait(flags, timeout, ToReset(reset));
    }

    template<std::same_as<bool> TReset>
    [[deprecated("Pass the flags first, and EventReset::BeforeWait last in place of true.")]]
    ReturnCode Wait(TReset reset, uint32_t flags)
    {
        return Wait(flags, ToReset(reset));
    }

    template<std::same_as<bool> TReset>
    [[deprecated("Pass the flags first, and EventReset::BeforeWait last in place of true.")]]
    ReturnCode WaitAll(TReset reset, uint32_t flags, TimeSpan timeout)
    {
        return WaitAll(flags, timeout, ToReset(reset));
    }

    template<std::same_as<bool> TReset>
    [[deprecated("Pass the flags first, and EventReset::BeforeWait last in place of true.")]]
    ReturnCode WaitAll(TReset reset, uint32_t flags)
    {
        return WaitAll(flags, ToReset(reset));
    }

private:
    struct k_event _event;

    static constexpr EventReset ToReset(bool reset)
    {
        return reset ? EventReset::BeforeWait : EventReset::None;
    }

    ReturnCode Wait(uint32_t flags, uint32_t& set, k_timeout_t timeout, EventReset reset)
    {
        set = k_event_wait(&_event, flags, reset == EventReset::BeforeWait, timeout);
        return set != 0 ? ReturnCode::Success : ReturnCode::Timeout;
    }

    ReturnCode WaitAll(uint32_t flags, k_timeout_t timeout, EventReset reset)
    {
        auto result = k_event_wait_all(&_event, flags, reset == EventReset::BeforeWait, timeout);
        return result == flags ? ReturnCode::Success : ReturnCode::Timeout;
    }
};

}
