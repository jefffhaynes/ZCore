#pragma once

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/task_wdt/task_wdt.h>

#include "CoreString.h"
#include "CriticalSection.h"
#include "ErrorConverter.h"
#include "EventHandler.h"
#include "TimeSpan.h"

#if !defined(CONFIG_TASK_WDT)
#error "ThreadWatchdog needs CONFIG_TASK_WDT"
#endif

namespace ZCore
{

// Restarts the SoC when a watched thread stops feeding its Channel. Up to Zephyr 4.5, hardware that fails
// to start isn't reported. An STM32WB0's fails because it can't pause under a debugger.
class ThreadWatchdog
{
public:
    typedef void (*RestartHandler)();

    // Gives the channel's name, in an interrupt, just before the restart.
    static inline EventHandler<StringLiteral> Hung;

    // `hardware` can be null, and can't be a Watchdog's as well. Only once: InvalidState for other arguments than the
    // first.
    static ReturnCode Start(const struct device* hardware = nullptr, RestartHandler restart = Restart)
    {
        if(restart == nullptr)
        {
            return ReturnCode::NullArgument;
        }

        if(hardware != nullptr && !device_is_ready(hardware))
        {
            return ReturnCode::InvalidState;
        }

        if(hardware != nullptr && !IS_ENABLED(CONFIG_TASK_WDT_HW_FALLBACK))
        {
            return ReturnCode::NotSupported;
        }

        // Zephyr keeps hardware that refused its timeout. Starting without any would then run that with no
        // timeout set, which can reset the SoC at once.
        if(!atomic_cas(&_state, NotStarted, Starting) &&
            (hardware == nullptr || !atomic_cas(&_state, Refused, Starting)))
        {
            const auto isRepeat = atomic_get(&_state) == Started && hardware == _hardware && restart == _restart;
            return isRepeat ? ReturnCode::Success : ReturnCode::InvalidState;
        }

        _hardware = hardware;
        _restart = restart;

        auto err = task_wdt_init(hardware);
        atomic_set(&_state, err == 0 ? Started : Refused);

        return ErrorConverter::Convert(err);
    }

    static void Restart()
    {
        sys_reboot(SYS_REBOOT_COLD);
    }

    // One for each watched thread, which is watched from its first Feed() after Start().
    class Channel
    {
    public:
        constexpr Channel(StringLiteral name, TimeSpan timeout) :
            _name(name), _milliseconds(ToMilliseconds(timeout))
        {
        }

        Channel(const Channel&) = delete;
        Channel& operator=(const Channel&) = delete;
        Channel(Channel&&) = delete;
        Channel& operator=(Channel&&) = delete;

        ~Channel()
        {
            Stop();
        }

        // A no-op until Start().
        ReturnCode Feed()
        {
            if(_id >= 0)
            {
                // Zephyr's timer can expire during a feed, and then names a channel that still has time. With
                // interrupts off it can't, except on another CPU.
                CriticalSection section;
                return ErrorConverter::Convert(task_wdt_feed(_id));
            }

            if(atomic_get(&_state) != Started)
            {
                return ReturnCode::Success;
            }

            auto id = task_wdt_add(_milliseconds, OnHang, this);
            auto rc = ErrorConverter::Convert(id);
            CHECK_RETURN_CODE(rc);

            _id = id;

            return ReturnCode::Success;
        }

        void Stop()
        {
            if(_id >= 0)
            {
                (void) task_wdt_delete(_id);
                _id = -1;
            }
        }

    private:
        StringLiteral _name;
        uint32_t _milliseconds;
        int _id = -1;

        // 0, which Zephyr refuses, for a timeout it can't count.
        static constexpr uint32_t ToMilliseconds(TimeSpan timeout)
        {
            const auto milliseconds = timeout.ToMilliseconds();

            // Negated so that NaN fails too.
            if(!(milliseconds > 0 && milliseconds <= UINT32_MAX))
            {
                return 0;
            }

            // Rounded up, so a thread never gets less time than it asked for.
            const auto whole = static_cast<uint32_t>(milliseconds);
            return whole < milliseconds ? whole + 1 : whole;
        }

        static void OnHang(int, void* context)
        {
            (void) Hung.Invoke(static_cast<const Channel*>(context)->_name);
            _restart();
        }
    };

private:
    enum State : atomic_val_t
    {
        NotStarted,
        Starting,
        Started,
        Refused
    };

    static inline atomic_t _state = NotStarted;
    static inline const struct device* _hardware = nullptr;
    static inline RestartHandler _restart = Restart;
};

}
