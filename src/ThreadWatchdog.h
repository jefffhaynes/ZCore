#pragma once

#include <zephyr/device.h>
#include <zephyr/kernel.h>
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
// Zephyr 4.3 doesn't check that the hardware watchdog started, and it doesn't where the driver can't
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

        if(hardware != nullptr && !IS_ENABLED(CONFIG_TASK_WDT_HW_FALLBACK))
        {
            return ReturnCode::NotSupported;
        }

        // Zephyr would install a second timeout. It also keeps hardware that refused its timeout, and a
        // start without hardware would then run it with none set, which can reset the SoC at once.
        if(!atomic_cas(&_state, NotStarted, Starting) &&
            (hardware == nullptr || !atomic_cas(&_state, Refused, Starting)))
        {
            return ReturnCode::InvalidState;
        }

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
            // Before Zephyr notes its own, so that OnHang can't take a real hang for a wrong one.
            atomic_set(&_fedAt, static_cast<atomic_val_t>(k_uptime_get_32()));

            if(_id >= 0)
            {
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
        uint32_t _milliseconds;
        int _id = -1;
        atomic_t _fedAt = 0;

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
            const auto* channel = static_cast<const Channel*>(context);
            const auto fedAt = static_cast<uint32_t>(atomic_get(&channel->_fedAt));

            // Zephyr can name a channel that still has time, if its timer expires during another's feed.
            // That feed then sets the timer again.
            if(k_uptime_get_32() - fedAt < channel->_milliseconds)
            {
                return;
            }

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
        Started,
        Refused
    };

    static inline atomic_t _state = NotStarted;
    static inline RestartHandler _restart = Restart;
};
