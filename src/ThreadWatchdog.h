#pragma once

#include <cmath>
#include <zephyr/device.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/task_wdt/task_wdt.h>

#include "CoreString.h"
#include "ErrorConverter.h"
#include "EventHandler.h"
#include "TimeSpan.h"

#if !defined(CONFIG_TASK_WDT)
#error "ThreadWatchdog needs CONFIG_TASK_WDT"
#endif

// Restarts the SoC when a watched thread stops feeding its Channel, through Zephyr's task watchdog.
// Zephyr doesn't check that the hardware watchdog started, and it doesn't where the driver can't
// pause under a debugger, as on the STM32WB0.
class ThreadWatchdog
{
public:
    typedef void (*RestartHandler)();

    // The hung thread's channel name. Raised in an interrupt, just before the restart.
    static inline EventHandler<StringLiteral> Hung;

    // `hardware` can be null. It can't be a Watchdog's as well.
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

        // A second task_wdt_init would install another timeout on the hardware.
        if(!atomic_cas(&_state, NotStarted, Starting))
        {
            return ReturnCode::InvalidState;
        }

        _restart = restart;

        auto err = task_wdt_init(hardware);
        atomic_set(&_state, err == 0 ? Started : NotStarted);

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
        constexpr Channel(StringLiteral name, TimeSpan timeout) : _name(name), _timeout(timeout)
        {
        }

        // The task watchdog points at this one.
        Channel(const Channel&) = delete;
        Channel& operator=(const Channel&) = delete;
        Channel(Channel&&) = delete;
        Channel& operator=(Channel&&) = delete;

        ~Channel()
        {
            Stop();
        }

        // A no-op until Start(). OutOfMemory if CONFIG_TASK_WDT_CHANNELS are all taken.
        ReturnCode Feed()
        {
            if(_id >= 0)
            {
                return ErrorConverter::Convert(task_wdt_feed(_id));
            }

            if(atomic_get(&_state) != Started)
            {
                return ReturnCode::Success;
            }

            // Rounded up, so a thread never gets less time than it asked for.
            const auto milliseconds = std::ceil(_timeout.ToMilliseconds());

            // Negated so that NaN fails too.
            if(!(milliseconds >= 1 && milliseconds <= UINT32_MAX))
            {
                return ReturnCode::InvalidArgument;
            }

            auto id = task_wdt_add(static_cast<uint32_t>(milliseconds), OnHang, this);
            auto rc = ErrorConverter::Convert(id);
            CHECK_RETURN_CODE(rc);

            _id = id;

            return ReturnCode::Success;
        }

        // Unwatched until the next Feed().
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
        TimeSpan _timeout;
        int _id = -1;

        static void OnHang(int, void* context)
        {
            const auto* channel = static_cast<const Channel*>(context);

            // It restarts whatever the subscribers return.
            (void) Hung.Invoke(channel->_name);
            _restart();
        }
    };

private:
    enum State : atomic_val_t
    {
        NotStarted,
        Starting,
        Started
    };

    static inline atomic_t _state = NotStarted;
    static inline RestartHandler _restart = Restart;
};
