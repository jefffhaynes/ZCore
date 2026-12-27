#pragma once

#if !defined(CONFIG_HAS_NRFX)
#error "DelayLine.h exposes nRF TIMER tasks and events for (D)PPI; this SoC has no equivalent"
#endif

#include "EventHandler.h"
#include "ErrorConverter.h"
#include "Debug.h"
#include "Work.h"
#include "EventAddress.h"
#include "TaskAddress.h"
#include "TimerTicks.h"
#include "Flags.h"
#include <nrfx_timer.h>

namespace ZCore
{

class DelayLine
{
public:
    DelayLine(nrfx_timer_t timer) : _timer(timer)
    {
    }

    // Only once: InvalidState for another period than the first.
    ReturnCode Initialize(TimeSpan period)
    {
        uint32_t ticks = 0;
        auto rc = TimerTicks::FromPeriod(period, NRFX_TIMER_BASE_FREQUENCY_GET(&_timer), ticks);
        CHECK_RETURN_CODE(rc);

        if (_ticks != 0)
        {
            return ticks == _ticks ? ReturnCode::Success : ReturnCode::InvalidState;
        }

        nrfx_timer_config_t config = 
        {
            .frequency = NRF_TIMER_BASE_FREQUENCY_GET(_timer.p_reg),
            .mode = NRF_TIMER_MODE_TIMER,
            .bit_width = NRF_TIMER_BIT_WIDTH_32,
            .interrupt_priority = NRFX_TIMER_DEFAULT_CONFIG_IRQ_PRIORITY,
            .p_context = this
        };

        auto err = nrfx_timer_init(&_timer, &config, nullptr);
        rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        auto flags = Flags::Combine(NRF_TIMER_SHORT_COMPARE0_STOP_MASK, NRF_TIMER_SHORT_COMPARE0_CLEAR_MASK);
        nrfx_timer_extended_compare(&_timer, NRF_TIMER_CC_CHANNEL0, ticks, 
            flags, false);

        _ticks = ticks;

        return ReturnCode::Success;
    }

    EventAddress GetTickEventAddress()
    {
        auto addressValue = nrfx_timer_compare_event_address_get(&_timer, NRF_TIMER_CC_CHANNEL0);
        return EventAddress(addressValue);
    }

    
    TaskAddress GetStartTaskAddress()
    {
        auto addressValue = nrfx_timer_task_address_get(&_timer, NRF_TIMER_TASK_START);
        return TaskAddress(addressValue);
    }

private:
    nrfx_timer_t _timer;
    uint32_t _ticks = 0;
};

}
